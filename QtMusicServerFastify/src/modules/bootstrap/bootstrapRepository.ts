import type { CreateAccountInput } from '../accounts/accountTypes.js';

export interface BootstrapStatusRecord {
  initialized: boolean;
  codeDigest: string | null;
  failedAttempts: number;
  blockedUntilMs: number;
}

export type BootstrapOwnerResult =
  | { kind: 'created'; userId: string }
  | { kind: 'invalid-code' }
  | { kind: 'rate-limited'; retryAfterMs: number }
  | { kind: 'initialized' };

export interface BootstrapRepository {
  initializeCode(codeDigest: string, nowMs: number): Promise<boolean>;
  status(): Promise<BootstrapStatusRecord>;
  createOwner(input: {
    code: string;
    owner: CreateAccountInput;
    nowMs: number;
    maxAttempts: number;
    blockMs: number;
  }): Promise<BootstrapOwnerResult>;
}
