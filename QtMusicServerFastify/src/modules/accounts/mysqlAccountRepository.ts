import type {
  AccountRepository,
  AccountSqlPool
} from './accountRepository.js';
import type { ExecuteValues, RowDataPacket } from 'mysql2/promise';
import {
  normalizeAccountInput,
  type AccountRecord,
  type AccountRole,
  type CreateAccountInput
} from './accountTypes.js';

type SqlRow = RowDataPacket & Record<string, unknown>;

const selectAccount = `SELECT
  u.user_id AS userId,
  u.username AS username,
  u.password_hash AS passwordHash,
  COALESCE(p.display_name, u.nickname, u.username) AS displayName,
  COALESCE(r.role, 'user') AS role,
  p.disabled_at AS disabledAt
FROM users u
LEFT JOIN account_profiles p ON p.user_id = u.user_id
LEFT JOIN account_roles r ON r.user_id = u.user_id`;

function mapAccount(row: SqlRow): AccountRecord {
  return {
    userId: String(row.userId ?? row.user_id),
    username: String(row.username),
    passwordHash: String(row.passwordHash ?? row.password_hash),
    displayName: String(row.displayName ?? row.display_name ?? row.username),
    role: String(row.role ?? 'user') as AccountRole,
    disabledAt: row.disabledAt == null && row.disabled_at == null
      ? null
      : String(row.disabledAt ?? row.disabled_at)
  };
}

async function rows(pool: AccountSqlPool, sql: string, values: ExecuteValues = []) {
  const [result] = await pool.execute<SqlRow[]>(sql, values);
  return result;
}

export class MySqlAccountRepository implements AccountRepository {
  constructor(private readonly pool: AccountSqlPool) {}

  async countOwners(): Promise<number> {
    const result = await rows(
      this.pool,
      "SELECT COUNT(*) AS count FROM account_roles WHERE role = 'owner'"
    );
    return Number(result[0]?.count ?? 0);
  }

  async findByUsername(username: string): Promise<AccountRecord | null> {
    const result = await rows(
      this.pool,
      `${selectAccount} WHERE u.username = ? LIMIT 1`,
      [username.trim()]
    );
    return result[0] ? mapAccount(result[0]) : null;
  }

  async findById(userId: string): Promise<AccountRecord | null> {
    const result = await rows(
      this.pool,
      `${selectAccount} WHERE u.user_id = ? LIMIT 1`,
      [userId]
    );
    return result[0] ? mapAccount(result[0]) : null;
  }

  async create(input: CreateAccountInput): Promise<AccountRecord> {
    const account = normalizeAccountInput(input);
    const connection = await this.pool.getConnection();
    try {
      await connection.beginTransaction();
      await connection.execute(
        `INSERT INTO users
         (user_id, username, password_hash, nickname, email, phone, created_at)
         VALUES (?, ?, ?, ?, '', '', ?)`,
        [
          account.userId,
          account.username,
          account.passwordHash,
          account.displayName,
          new Date().toISOString().slice(0, 23).replace('T', ' ')
        ]
      );
      await connection.execute(
        `INSERT INTO account_profiles (user_id, display_name, disabled_at)
         VALUES (?, ?, NULL)`,
        [account.userId, account.displayName]
      );
      await connection.execute(
        'INSERT INTO account_roles (user_id, role) VALUES (?, ?)',
        [account.userId, account.role]
      );
      await connection.commit();
      return { ...account, disabledAt: null };
    } catch (error) {
      await connection.rollback();
      throw error;
    } finally {
      connection.release();
    }
  }

  async list(): Promise<AccountRecord[]> {
    return (await rows(this.pool, `${selectAccount} ORDER BY u.user_id`)).map(mapAccount);
  }

  async setDisabled(userId: string, disabled: boolean): Promise<boolean> {
    const [result] = await this.pool.execute(
      `INSERT INTO account_profiles (user_id, display_name, disabled_at)
       SELECT u.user_id, COALESCE(NULLIF(u.nickname, ''), u.username), ?
       FROM users u WHERE u.user_id = ?
       ON DUPLICATE KEY UPDATE disabled_at = VALUES(disabled_at)`,
      [disabled ? new Date().toISOString().slice(0, 23).replace('T', ' ') : null, userId]
    );
    return Number((result as { affectedRows?: number }).affectedRows ?? 0) > 0;
  }
}
