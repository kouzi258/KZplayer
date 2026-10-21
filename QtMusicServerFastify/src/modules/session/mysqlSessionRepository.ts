import type { ResultSetHeader, RowDataPacket } from 'mysql2/promise';
import type { AccountSqlPool } from '../accounts/accountRepository.js';
import type { SessionRepository } from './sessionRepository.js';
import type {
  AccountSessionRecord,
  NewAccountSession,
  RotateSessionInput,
  RotateSessionResult
} from './sessionTypes.js';

type SessionRow = RowDataPacket & {
  session_id: string;
  family_id: string;
  user_id: string;
  device_id: string;
  access_digest: string;
  access_expires_at_ms: number | string;
  refresh_expires_at_ms: number | string;
  revoked_at_ms: number | string | null;
  consumed_at_ms?: number | string | null;
};

function record(row: SessionRow): AccountSessionRecord {
  return {
    sessionId: row.session_id,
    familyId: row.family_id,
    userId: row.user_id,
    deviceId: row.device_id,
    accessDigest: row.access_digest,
    accessExpiresAtMs: Number(row.access_expires_at_ms),
    refreshExpiresAtMs: Number(row.refresh_expires_at_ms),
    revokedAtMs: row.revoked_at_ms == null ? null : Number(row.revoked_at_ms)
  };
}

export class MySqlSessionRepository implements SessionRepository {
  constructor(private readonly pool: AccountSqlPool) {}

  async create(session: NewAccountSession): Promise<void> {
    const connection = await this.pool.getConnection();
    try {
      await connection.beginTransaction();
      await connection.execute(
        `INSERT INTO account_device_sessions
         (session_id, family_id, user_id, device_id, access_digest,
          access_expires_at_ms, refresh_expires_at_ms, revoked_at_ms)
         VALUES (?, ?, ?, ?, ?, ?, ?, NULL)`,
        [session.sessionId, session.familyId, session.userId, session.deviceId,
          session.accessDigest, session.accessExpiresAtMs, session.refreshExpiresAtMs]
      );
      await connection.execute(
        `INSERT INTO account_refresh_tokens
         (token_digest, session_id, expires_at_ms, consumed_at_ms)
         VALUES (?, ?, ?, NULL)`,
        [session.refreshDigest, session.sessionId, session.refreshExpiresAtMs]
      );
      await connection.commit();
    } catch (error) {
      await connection.rollback();
      throw error;
    } finally {
      connection.release();
    }
  }

  async findByAccessDigest(
    digest: string,
    nowMs: number
  ): Promise<AccountSessionRecord | null> {
    const [rows] = await this.pool.execute<SessionRow[]>(
      `SELECT * FROM account_device_sessions
       WHERE access_digest = ? AND revoked_at_ms IS NULL
         AND access_expires_at_ms > ? LIMIT 1`,
      [digest, nowMs]
    );
    return rows[0] ? record(rows[0]) : null;
  }

  async rotateRefresh(input: RotateSessionInput): Promise<RotateSessionResult> {
    const connection = await this.pool.getConnection();
    try {
      await connection.beginTransaction();
      const [rows] = await connection.execute<SessionRow[]>(
        `SELECT s.*, r.consumed_at_ms
         FROM account_refresh_tokens r
         JOIN account_device_sessions s ON s.session_id = r.session_id
         WHERE r.token_digest = ? FOR UPDATE`,
        [input.refreshDigest]
      );
      const row = rows[0];
      if (!row) {
        await connection.commit();
        return { kind: 'invalid' };
      }
      if (row.consumed_at_ms != null) {
        await connection.execute(
          `UPDATE account_device_sessions SET revoked_at_ms = ?
           WHERE family_id = ? AND revoked_at_ms IS NULL`,
          [input.nowMs, row.family_id]
        );
        await connection.commit();
        return { kind: 'replayed' };
      }
      if (row.revoked_at_ms != null || Number(row.refresh_expires_at_ms) <= input.nowMs) {
        await connection.commit();
        return { kind: 'invalid' };
      }

      await connection.execute(
        `UPDATE account_refresh_tokens SET consumed_at_ms = ?
         WHERE token_digest = ?`,
        [input.nowMs, input.refreshDigest]
      );
      await connection.execute(
        `UPDATE account_device_sessions
         SET access_digest = ?, access_expires_at_ms = ?, refresh_expires_at_ms = ?
         WHERE session_id = ?`,
        [input.replacementAccessDigest, input.accessExpiresAtMs,
          input.refreshExpiresAtMs, row.session_id]
      );
      await connection.execute(
        `INSERT INTO account_refresh_tokens
         (token_digest, session_id, expires_at_ms, consumed_at_ms)
         VALUES (?, ?, ?, NULL)`,
        [input.replacementRefreshDigest, row.session_id, input.refreshExpiresAtMs]
      );
      await connection.commit();
      return {
        kind: 'rotated',
        session: record({
          ...row,
          access_digest: input.replacementAccessDigest,
          access_expires_at_ms: input.accessExpiresAtMs,
          refresh_expires_at_ms: input.refreshExpiresAtMs
        })
      };
    } catch (error) {
      await connection.rollback();
      throw error;
    } finally {
      connection.release();
    }
  }

  async revokeAccess(digest: string, revokedAtMs: number): Promise<void> {
    await this.pool.execute<ResultSetHeader>(
      `UPDATE account_device_sessions SET revoked_at_ms = ?
       WHERE access_digest = ? AND revoked_at_ms IS NULL`,
      [revokedAtMs, digest]
    );
  }

  async revokeDevice(deviceId: string, revokedAtMs: number): Promise<void> {
    await this.pool.execute<ResultSetHeader>(
      `UPDATE account_device_sessions SET revoked_at_ms = ?
       WHERE device_id = ? AND revoked_at_ms IS NULL`,
      [revokedAtMs, deviceId]
    );
  }
}
