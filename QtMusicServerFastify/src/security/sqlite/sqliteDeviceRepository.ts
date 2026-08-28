import { createHash } from 'node:crypto';
import { mkdir } from 'node:fs/promises';
import { dirname } from 'node:path';
import Database from 'better-sqlite3';
import type {
  DeviceIdentity,
  DeviceRecord,
  DeviceRepository,
  RegisterDeviceInput
} from '../deviceRepository.js';

type DeviceRow = {
  device_id: string;
  display_name: string;
  token_hint: string;
  created_at_ms: number;
  last_seen_at_ms: number;
  revoked_at_ms: number | null;
};

function tokenHash(token: string): string {
  return createHash('sha256')
    .update('qtmusic-device-token-v1\0', 'utf8')
    .update(token, 'utf8')
    .digest('hex');
}

function record(row: DeviceRow): DeviceRecord {
  return {
    deviceId: row.device_id,
    displayName: row.display_name,
    tokenHint: row.token_hint,
    createdAtMs: row.created_at_ms,
    lastSeenAtMs: row.last_seen_at_ms,
    revokedAtMs: row.revoked_at_ms
  };
}

export class SqliteDeviceRepository implements DeviceRepository {
  private database: Database.Database | null = null;

  constructor(private readonly databasePath: string) {}

  private async ready(): Promise<Database.Database> {
    if (this.database) return this.database;
    await mkdir(dirname(this.databasePath), { recursive: true });
    const database = new Database(this.databasePath);
    database.pragma('journal_mode = WAL');
    database.pragma('busy_timeout = 3000');
    database.exec(`
      CREATE TABLE IF NOT EXISTS devices (
        device_id TEXT PRIMARY KEY,
        display_name TEXT NOT NULL,
        token_hash TEXT NOT NULL UNIQUE,
        token_hint TEXT NOT NULL,
        created_at_ms INTEGER NOT NULL,
        last_seen_at_ms INTEGER NOT NULL,
        revoked_at_ms INTEGER
      );
      CREATE INDEX IF NOT EXISTS idx_devices_token_hash
        ON devices(token_hash);
    `);
    this.database = database;
    return database;
  }

  async register(input: RegisterDeviceInput): Promise<DeviceRecord> {
    const database = await this.ready();
    const deviceId = input.deviceId.trim();
    const displayName = input.displayName.trim();
    if (!deviceId || !displayName || input.token.length < 32) {
      throw new Error('Invalid device registration');
    }
    database.prepare(`
      INSERT INTO devices(
        device_id, display_name, token_hash, token_hint,
        created_at_ms, last_seen_at_ms, revoked_at_ms
      ) VALUES(?, ?, ?, ?, ?, ?, NULL)
      ON CONFLICT(device_id) DO UPDATE SET
        display_name = excluded.display_name,
        token_hash = excluded.token_hash,
        token_hint = excluded.token_hint,
        last_seen_at_ms = excluded.last_seen_at_ms,
        revoked_at_ms = NULL
    `).run(
      deviceId,
      displayName,
      tokenHash(input.token),
      input.token.slice(0, 8),
      input.nowMs,
      input.nowMs
    );
    const row = database.prepare(`
      SELECT device_id, display_name, token_hint,
             created_at_ms, last_seen_at_ms, revoked_at_ms
      FROM devices WHERE device_id = ?
    `).get(deviceId) as DeviceRow;
    return record(row);
  }

  async authenticate(token: string, nowMs: number): Promise<DeviceIdentity | null> {
    const trimmed = token.trim();
    if (!trimmed) return null;
    const database = await this.ready();
    const row = database.prepare(`
      SELECT device_id, display_name, token_hint,
             created_at_ms, last_seen_at_ms, revoked_at_ms
      FROM devices
      WHERE token_hash = ? AND revoked_at_ms IS NULL
    `).get(tokenHash(trimmed)) as DeviceRow | undefined;
    if (!row) return null;
    database.prepare(
      'UPDATE devices SET last_seen_at_ms = ? WHERE device_id = ?'
    ).run(nowMs, row.device_id);
    return { deviceId: row.device_id, displayName: row.display_name };
  }

  async list(): Promise<DeviceRecord[]> {
    const database = await this.ready();
    const rows = database.prepare(`
      SELECT device_id, display_name, token_hint,
             created_at_ms, last_seen_at_ms, revoked_at_ms
      FROM devices ORDER BY created_at_ms, device_id
    `).all() as DeviceRow[];
    return rows.map(record);
  }

  async revoke(deviceId: string, revokedAtMs: number): Promise<boolean> {
    const database = await this.ready();
    const result = database.prepare(`
      UPDATE devices SET revoked_at_ms = ?
      WHERE device_id = ? AND revoked_at_ms IS NULL
    `).run(revokedAtMs, deviceId.trim());
    return result.changes > 0;
  }

  async close(): Promise<void> {
    this.database?.close();
    this.database = null;
  }
}
