import type { AccountRole } from '../accounts/accountTypes.js';

export type RequestIdentity =
  | { kind: 'device'; deviceId: string }
  | { kind: 'account'; deviceId: string; userId: string; roles: AccountRole[] };

export interface AccountSessionRecord {
  sessionId: string;
  familyId: string;
  userId: string;
  deviceId: string;
  accessDigest: string;
  accessExpiresAtMs: number;
  refreshExpiresAtMs: number;
  revokedAtMs: number | null;
}

export interface NewAccountSession extends AccountSessionRecord {
  refreshDigest: string;
}

export interface RotateSessionInput {
  refreshDigest: string;
  replacementRefreshDigest: string;
  replacementAccessDigest: string;
  accessExpiresAtMs: number;
  refreshExpiresAtMs: number;
  nowMs: number;
}

export type RotateSessionResult =
  | { kind: 'rotated'; session: AccountSessionRecord }
  | { kind: 'replayed' }
  | { kind: 'invalid' };

export interface LoginSession {
  accessToken: string;
  refreshToken: string;
  accessExpiresAtMs: number;
  refreshExpiresAtMs: number;
  userId: string;
  username: string;
  displayName: string;
  roles: AccountRole[];
  deviceId: string;
}
