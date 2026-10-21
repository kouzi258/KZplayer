import { id } from '../../core/ids.js';
import { verifyPassword } from '../../security/passwordHasher.js';
import { issueOpaqueToken, tokenDigest } from '../../security/tokenCodec.js';
import type { AccountRepository } from '../accounts/accountRepository.js';
import type { SessionRepository } from './sessionRepository.js';
import type {
  LoginSession,
  RequestIdentity
} from './sessionTypes.js';

const accessLifetimeMs = 30 * 60 * 1000;
const refreshLifetimeMs = 30 * 24 * 60 * 60 * 1000;

export class SessionCredentialError extends Error {}

export class SessionService {
  constructor(
    private readonly accounts: AccountRepository,
    private readonly sessions: SessionRepository
  ) {}

  async login(
    deviceId: string,
    username: string,
    password: string
  ): Promise<LoginSession> {
    const account = await this.accounts.findByUsername(username);
    let validPassword = false;
    if (account && account.disabledAt === null) {
      try {
        validPassword = await verifyPassword(account.passwordHash, password);
      } catch {
        validPassword = false;
      }
    }
    if (!account || !validPassword) {
      throw new SessionCredentialError('Invalid username or password');
    }

    const nowMs = Date.now();
    const access = issueOpaqueToken('ats_');
    const refresh = issueOpaqueToken('rts_');
    const accessExpiresAtMs = nowMs + accessLifetimeMs;
    const refreshExpiresAtMs = nowMs + refreshLifetimeMs;
    await this.sessions.create({
      sessionId: id('session_'),
      familyId: id('family_'),
      userId: account.userId,
      deviceId,
      accessDigest: access.digest,
      refreshDigest: refresh.digest,
      accessExpiresAtMs,
      refreshExpiresAtMs,
      revokedAtMs: null
    });
    return {
      accessToken: access.token,
      refreshToken: refresh.token,
      accessExpiresAtMs,
      refreshExpiresAtMs,
      userId: account.userId,
      username: account.username,
      displayName: account.displayName,
      roles: [account.role],
      deviceId
    };
  }

  async refresh(refreshToken: string): Promise<LoginSession> {
    const nowMs = Date.now();
    const access = issueOpaqueToken('ats_');
    const refresh = issueOpaqueToken('rts_');
    const result = await this.sessions.rotateRefresh({
      refreshDigest: tokenDigest(refreshToken),
      replacementRefreshDigest: refresh.digest,
      replacementAccessDigest: access.digest,
      accessExpiresAtMs: nowMs + accessLifetimeMs,
      refreshExpiresAtMs: nowMs + refreshLifetimeMs,
      nowMs
    });
    if (result.kind !== 'rotated') {
      throw new SessionCredentialError('Invalid refresh credential');
    }
    const account = await this.accounts.findById(result.session.userId);
    if (!account || account.disabledAt !== null) {
      await this.sessions.revokeAccess(access.digest, nowMs);
      throw new SessionCredentialError('Invalid refresh credential');
    }
    return {
      accessToken: access.token,
      refreshToken: refresh.token,
      accessExpiresAtMs: nowMs + accessLifetimeMs,
      refreshExpiresAtMs: nowMs + refreshLifetimeMs,
      userId: account.userId,
      username: account.username,
      displayName: account.displayName,
      roles: [account.role],
      deviceId: result.session.deviceId
    };
  }

  async authenticateAccess(
    accessToken: string,
    nowMs: number
  ): Promise<RequestIdentity | null> {
    const session = await this.sessions.findByAccessDigest(tokenDigest(accessToken), nowMs);
    if (!session) return null;
    const account = await this.accounts.findById(session.userId);
    if (!account || account.disabledAt !== null) return null;
    return {
      kind: 'account',
      deviceId: session.deviceId,
      userId: account.userId,
      roles: [account.role]
    };
  }

  async logout(accessToken: string): Promise<void> {
    await this.sessions.revokeAccess(tokenDigest(accessToken), Date.now());
  }

  async revokeDevice(deviceId: string): Promise<void> {
    await this.sessions.revokeDevice(deviceId, Date.now());
  }
}
