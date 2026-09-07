import type {
  AccountSessionRecord,
  NewAccountSession,
  RotateSessionInput,
  RotateSessionResult
} from './sessionTypes.js';

export interface SessionRepository {
  create(session: NewAccountSession): Promise<void>;
  findByAccessDigest(digest: string, nowMs: number): Promise<AccountSessionRecord | null>;
  rotateRefresh(input: RotateSessionInput): Promise<RotateSessionResult>;
  revokeAccess(digest: string, revokedAtMs: number): Promise<void>;
  revokeDevice(deviceId: string, revokedAtMs: number): Promise<void>;
}
