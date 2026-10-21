import argon2 from 'argon2';
import type { Pool, PoolConnection, RowDataPacket } from 'mysql2/promise';
import type {
  BootstrapOwnerResult,
  BootstrapRepository,
  BootstrapStatusRecord
} from './bootstrapRepository.js';

type BootstrapRow = RowDataPacket & {
  initialized: number;
  code_digest: string | null;
  failed_attempts: number;
  blocked_until_ms: number;
};

function mysqlDate(nowMs: number): string {
  return new Date(nowMs).toISOString().slice(0, 23).replace('T', ' ');
}

async function lockedStatus(connection: PoolConnection): Promise<BootstrapRow> {
  const [rows] = await connection.execute<BootstrapRow[]>(
    'SELECT initialized,code_digest,failed_attempts,blocked_until_ms FROM server_bootstrap WHERE singleton_id=1 FOR UPDATE'
  );
  if (!rows[0]) throw new Error('Bootstrap state is not initialized');
  return rows[0];
}

export class MySqlBootstrapRepository implements BootstrapRepository {
  constructor(private readonly pool: Pool) {}

  async initializeCode(codeDigest: string, nowMs: number): Promise<boolean> {
    const connection = await this.pool.getConnection();
    try {
      await connection.beginTransaction();
      const [owners] = await connection.execute<(RowDataPacket & { count: number })[]>(
        "SELECT COUNT(*) AS count FROM account_roles WHERE role='owner'"
      );
      const initialized = Number(owners[0]?.count ?? 0) > 0;
      const [result] = await connection.execute(
        `INSERT IGNORE INTO server_bootstrap
         (singleton_id,initialized,code_digest,failed_attempts,blocked_until_ms,created_at,consumed_at)
         VALUES(1,?,?,0,0,?,NULL)`,
        [initialized ? 1 : 0, initialized ? null : codeDigest, mysqlDate(nowMs)]
      );
      if (initialized) {
        await connection.execute(
          'UPDATE server_bootstrap SET initialized=1,code_digest=NULL WHERE singleton_id=1'
        );
      }
      await connection.commit();
      return !initialized && Number((result as { affectedRows?: number }).affectedRows ?? 0) === 1;
    } catch (error) {
      await connection.rollback();
      throw error;
    } finally {
      connection.release();
    }
  }

  async status(): Promise<BootstrapStatusRecord> {
    const [rows] = await this.pool.execute<BootstrapRow[]>(
      'SELECT initialized,code_digest,failed_attempts,blocked_until_ms FROM server_bootstrap WHERE singleton_id=1'
    );
    const row = rows[0];
    if (!row) throw new Error('Bootstrap state is not initialized');
    return {
      initialized: Boolean(row.initialized),
      codeDigest: row.code_digest,
      failedAttempts: Number(row.failed_attempts),
      blockedUntilMs: Number(row.blocked_until_ms)
    };
  }

  async createOwner(input: Parameters<BootstrapRepository['createOwner']>[0]): Promise<BootstrapOwnerResult> {
    const connection = await this.pool.getConnection();
    try {
      await connection.beginTransaction();
      const state = await lockedStatus(connection);
      if (state.initialized || !state.code_digest) {
        await connection.rollback();
        return { kind: 'initialized' };
      }
      if (Number(state.blocked_until_ms) > input.nowMs) {
        await connection.rollback();
        return { kind: 'rate-limited', retryAfterMs: Number(state.blocked_until_ms) - input.nowMs };
      }
      const valid = await argon2.verify(state.code_digest, input.code);
      if (!valid) {
        const attempts = Number(state.failed_attempts) + 1;
        const blockedUntil = attempts >= input.maxAttempts ? input.nowMs + input.blockMs : 0;
        await connection.execute(
          'UPDATE server_bootstrap SET failed_attempts=?,blocked_until_ms=? WHERE singleton_id=1',
          [attempts >= input.maxAttempts ? 0 : attempts, blockedUntil]
        );
        await this.audit(connection, 'owner_bootstrap_rejected', input.nowMs, { reason: 'invalid-code' });
        await connection.commit();
        return blockedUntil > 0
          ? { kind: 'rate-limited', retryAfterMs: input.blockMs }
          : { kind: 'invalid-code' };
      }

      const owner = input.owner;
      await connection.execute(
        `INSERT INTO users(user_id,username,password_hash,nickname,email,phone,created_at)
         VALUES(?,?,?,?, '', '', ?)`,
        [owner.userId, owner.username, owner.passwordHash, owner.displayName, mysqlDate(input.nowMs)]
      );
      await connection.execute(
        'INSERT INTO account_profiles(user_id,display_name,disabled_at) VALUES(?,?,NULL)',
        [owner.userId, owner.displayName]
      );
      await connection.execute(
        "INSERT INTO account_roles(user_id,role) VALUES(?,'owner')",
        [owner.userId]
      );
      await connection.execute(
        `UPDATE server_bootstrap SET initialized=1,code_digest=NULL,failed_attempts=0,
         blocked_until_ms=0,consumed_at=? WHERE singleton_id=1`,
        [mysqlDate(input.nowMs)]
      );
      await this.audit(connection, 'owner_bootstrap_completed', input.nowMs, { userId: owner.userId });
      await connection.commit();
      return { kind: 'created', userId: owner.userId };
    } catch (error) {
      await connection.rollback();
      throw error;
    } finally {
      connection.release();
    }
  }

  private async audit(
    connection: PoolConnection,
    event: string,
    nowMs: number,
    details: Record<string, unknown>
  ) {
    await connection.execute(
      'INSERT INTO audit_events(event_type,actor_user_id,details,created_at_ms) VALUES(?,?,?,?)',
      [event, '', JSON.stringify(details), nowMs]
    );
  }
}
