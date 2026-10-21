import type { Store } from '../../storage/store.js';
import type { User } from '../../storage/types.js';
import type { AccountRepository } from './accountRepository.js';
import {
  normalizeAccountInput,
  type AccountRecord,
  type AccountRole,
  type CreateAccountInput
} from './accountTypes.js';

type LegacyAccount = User & {
  displayName?: string;
  role?: AccountRole;
  disabledAt?: string | null;
};

function toAccount(user: LegacyAccount): AccountRecord {
  return {
    userId: user.userId,
    username: user.username,
    passwordHash: user.passwordHash,
    displayName: user.displayName || user.nickname || user.username,
    role: user.role ?? 'user',
    disabledAt: user.disabledAt ?? null
  };
}

export class LegacyAccountRepository implements AccountRepository {
  constructor(private readonly store: Store) {}

  async countOwners(): Promise<number> {
    return (await this.accounts()).filter((account) => account.role === 'owner').length;
  }

  async findByUsername(username: string): Promise<AccountRecord | null> {
    const key = username.trim().toLocaleLowerCase('en-US');
    return (await this.accounts()).find((account) =>
      account.username.toLocaleLowerCase('en-US') === key) ?? null;
  }

  async findById(userId: string): Promise<AccountRecord | null> {
    return (await this.accounts()).find((account) => account.userId === userId) ?? null;
  }

  async create(input: CreateAccountInput): Promise<AccountRecord> {
    const account = normalizeAccountInput(input);
    return this.store.update((data) => {
      const users = data.users as LegacyAccount[];
      const usernameKey = account.username.toLocaleLowerCase('en-US');
      if (users.some((user) => user.userId === account.userId
          || user.username.toLocaleLowerCase('en-US') === usernameKey)) {
        throw new Error('Account id or username already exists');
      }
      if (account.role === 'owner'
          && users.some((user) => (user.role ?? 'user') === 'owner')) {
        throw new Error('Owner account already exists');
      }
      const row: LegacyAccount = {
        userId: account.userId,
        username: account.username,
        passwordHash: account.passwordHash,
        nickname: account.displayName,
        email: '',
        phone: '',
        createdAt: new Date().toISOString(),
        displayName: account.displayName,
        role: account.role,
        disabledAt: null
      };
      users.push(row);
      return toAccount(row);
    });
  }

  async list(): Promise<AccountRecord[]> {
    return (await this.accounts()).sort((left, right) =>
      left.userId.localeCompare(right.userId));
  }

  async setDisabled(userId: string, disabled: boolean): Promise<boolean> {
    return this.store.update((data) => {
      const user = (data.users as LegacyAccount[]).find((item) => item.userId === userId);
      if (!user) return false;
      user.disabledAt = disabled ? new Date().toISOString() : null;
      return true;
    });
  }

  private async accounts(): Promise<AccountRecord[]> {
    return (await this.store.users()).map((user) => toAccount(user as LegacyAccount));
  }
}
