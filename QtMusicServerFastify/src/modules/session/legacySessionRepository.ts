import type { Store } from '../../storage/store.js';
import type { Token } from '../../storage/types.js';
import type { SessionRepository } from './sessionRepository.js';
import type {
  AccountSessionRecord,
  NewAccountSession,
  RotateSessionInput,
  RotateSessionResult
} from './sessionTypes.js';

type LegacySessionRow = Token & NewAccountSession & {
  kind: 'account-session';
  consumedRefreshDigests: string[];
};

function isSession(row: Token): row is LegacySessionRow {
  return (row as Partial<LegacySessionRow>).kind === 'account-session';
}

function record(row: LegacySessionRow): AccountSessionRecord {
  return {
    sessionId: row.sessionId,
    familyId: row.familyId,
    userId: row.userId,
    deviceId: row.deviceId,
    accessDigest: row.accessDigest,
    accessExpiresAtMs: row.accessExpiresAtMs,
    refreshExpiresAtMs: row.refreshExpiresAtMs,
    revokedAtMs: row.revokedAtMs
  };
}

export class LegacySessionRepository implements SessionRepository {
  constructor(private readonly store: Store) {}

  async create(session: NewAccountSession): Promise<void> {
    await this.store.update((data) => {
      (data.tokens as LegacySessionRow[]).push({
        ...session,
        kind: 'account-session',
        token: session.accessDigest,
        createdAt: new Date().toISOString(),
        consumedRefreshDigests: []
      });
    });
  }

  async findByAccessDigest(
    digest: string,
    nowMs: number
  ): Promise<AccountSessionRecord | null> {
    const row = (await this.store.tokens()).find((item) =>
      isSession(item)
      && item.accessDigest === digest
      && item.revokedAtMs === null
      && item.accessExpiresAtMs > nowMs);
    return row && isSession(row) ? record(row) : null;
  }

  async rotateRefresh(input: RotateSessionInput): Promise<RotateSessionResult> {
    return this.store.update((data) => {
      const sessions = data.tokens.filter(isSession);
      const replayed = sessions.find((item) =>
        item.consumedRefreshDigests.includes(input.refreshDigest));
      if (replayed) {
        for (const item of sessions) {
          if (item.familyId === replayed.familyId && item.revokedAtMs === null) {
            item.revokedAtMs = input.nowMs;
          }
        }
        return { kind: 'replayed' };
      }

      const row = sessions.find((item) => item.refreshDigest === input.refreshDigest);
      if (!row || row.revokedAtMs !== null || row.refreshExpiresAtMs <= input.nowMs) {
        return { kind: 'invalid' };
      }
      row.consumedRefreshDigests.push(row.refreshDigest);
      row.refreshDigest = input.replacementRefreshDigest;
      row.accessDigest = input.replacementAccessDigest;
      row.token = input.replacementAccessDigest;
      row.accessExpiresAtMs = input.accessExpiresAtMs;
      row.refreshExpiresAtMs = input.refreshExpiresAtMs;
      return { kind: 'rotated', session: record(row) };
    });
  }

  async revokeAccess(digest: string, revokedAtMs: number): Promise<void> {
    await this.store.update((data) => {
      const row = data.tokens.find((item) =>
        isSession(item) && item.accessDigest === digest);
      if (row && isSession(row) && row.revokedAtMs === null) row.revokedAtMs = revokedAtMs;
    });
  }

  async revokeDevice(deviceId: string, revokedAtMs: number): Promise<void> {
    await this.store.update((data) => {
      for (const row of data.tokens) {
        if (isSession(row) && row.deviceId === deviceId && row.revokedAtMs === null) {
          row.revokedAtMs = revokedAtMs;
        }
      }
    });
  }
}
