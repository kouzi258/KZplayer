import argon2 from 'argon2';
import { randomInt } from 'node:crypto';
import { id } from '../../core/ids.js';
import { hashPassword } from '../../security/passwordHasher.js';
import type { BootstrapOwnerResult, BootstrapRepository } from './bootstrapRepository.js';

const codeHashOptions = {
  type: argon2.argon2id,
  memoryCost: 19_456,
  timeCost: 2,
  parallelism: 1,
  hashLength: 32
} as const;

export class BootstrapService {
  private preparedCode: string | null = null;

  constructor(
    private readonly repository: BootstrapRepository,
    private readonly options: { maxAttempts: number; blockMs: number }
  ) {}

  async prepare(): Promise<string | null> {
    const code = String(randomInt(0, 100_000_000)).padStart(8, '0');
    const digest = await argon2.hash(code, codeHashOptions);
    this.preparedCode = await this.repository.initializeCode(digest, Date.now()) ? code : null;
    return this.preparedCode;
  }

  takePreparedCode(): string | null {
    const code = this.preparedCode;
    this.preparedCode = null;
    return code;
  }

  async status() {
    const state = await this.repository.status();
    return {
      initialized: state.initialized,
      rateLimited: state.blockedUntilMs > Date.now(),
      retryAfterMs: Math.max(0, state.blockedUntilMs - Date.now())
    };
  }

  async createOwner(input: {
    code: string;
    username: string;
    password: string;
    displayName?: string;
  }): Promise<BootstrapOwnerResult> {
    const username = input.username.trim();
    if (!/^.{3,128}$/u.test(username)) throw new Error('Owner username must contain 3 to 128 characters');
    if (input.password.length < 10) throw new Error('Owner password must contain at least 10 characters');
    return this.repository.createOwner({
      code: input.code,
      owner: {
        userId: id('account_'),
        username,
        passwordHash: await hashPassword(input.password),
        displayName: input.displayName?.trim() || username,
        role: 'owner'
      },
      nowMs: Date.now(),
      maxAttempts: this.options.maxAttempts,
      blockMs: this.options.blockMs
    });
  }
}
