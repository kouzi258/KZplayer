import assert from 'node:assert/strict';
import { mkdtemp, readFile, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import test from 'node:test';
import type {
  AccountRecord,
  CreateAccountInput
} from '../src/modules/accounts/accountTypes.js';
import type {
  AccountRepository,
  AccountSqlPool
} from '../src/modules/accounts/accountRepository.js';
import { LegacyAccountRepository } from '../src/modules/accounts/legacyAccountRepository.js';
import { MySqlAccountRepository } from '../src/modules/accounts/mysqlAccountRepository.js';
import { JsonFileStore } from '../src/storage/jsonStore.js';
import { schemaStatements } from '../src/storage/mysql/schema.js';

async function accountRepositoryContract(
  repository: AccountRepository
): Promise<void> {
  const owner = await repository.create({
    userId: 'user-owner',
    username: 'owner',
    passwordHash: 'owner-hash',
    displayName: 'Owner',
    role: 'owner'
  });
  assert.equal(owner.role, 'owner');
  assert.equal(await repository.countOwners(), 1);
  assert.equal((await repository.findByUsername('owner'))?.userId, 'user-owner');
  assert.equal((await repository.findById('user-owner'))?.displayName, 'Owner');

  await assert.rejects(() => repository.create({
    userId: 'other-owner',
    username: 'other-owner',
    passwordHash: 'hash',
    displayName: 'Other Owner',
    role: 'owner'
  }));

  const user = await repository.create({
    userId: 'user-listener',
    username: 'listener',
    passwordHash: 'listener-hash',
    displayName: 'Listener',
    role: 'user'
  });
  assert.equal(user.disabledAt, null);
  assert.equal(await repository.setDisabled(user.userId, true), true);
  assert.notEqual((await repository.findById(user.userId))?.disabledAt, null);
  assert.deepEqual((await repository.list()).map((item) => item.userId), [
    'user-listener',
    'user-owner'
  ]);
}

test('legacy account repository satisfies the account contract', async () => {
  const root = await mkdtemp(join(tmpdir(), 'qtmusic-legacy-accounts-'));
  try {
    await accountRepositoryContract(
      new LegacyAccountRepository(new JsonFileStore(join(root, 'store.json')))
    );
  } finally {
    await rm(root, { recursive: true, force: true });
  }
});

class MemoryAccountSqlPool {
  private records = new Map<string, AccountRecord>();
  private transactionBackup: Map<string, AccountRecord> | null = null;

  async execute(sql: string, values: unknown[] = []): Promise<[unknown, unknown]> {
    const normalized = sql.replace(/\s+/g, ' ').trim().toLowerCase();
    if (normalized.startsWith('select count(*)')) {
      const count = [...this.records.values()].filter((item) => item.role === 'owner').length;
      return [[{ count }], []];
    }
    if (normalized.startsWith('select')
        && normalized.includes('where u.username = ?')) {
      return [[...this.records.values()].filter((item) => item.username === values[0]), []];
    }
    if (normalized.startsWith('select')
        && normalized.includes('where u.user_id = ?')) {
      const record = this.records.get(String(values[0]));
      return [record ? [record] : [], []];
    }
    if (normalized.startsWith('select')
        && normalized.includes('order by u.user_id')) {
      return [[...this.records.values()].sort((left, right) =>
        left.userId.localeCompare(right.userId)), []];
    }
    if (normalized.startsWith('insert into account_profiles')
        && normalized.includes('select u.user_id')) {
      const record = this.records.get(String(values[1]));
      if (!record) return [{ affectedRows: 0 }, []];
      record.disabledAt = values[0] === null ? null : String(values[0]);
      return [{ affectedRows: 1 }, []];
    }
    if (normalized.startsWith('insert into users')) {
      const userId = String(values[0]);
      const username = String(values[1]);
      if (this.records.has(userId)
          || [...this.records.values()].some((item) => item.username === username)) {
        throw new Error('duplicate account');
      }
      this.records.set(userId, {
        userId,
        username,
        passwordHash: String(values[2]),
        displayName: String(values[3]),
        role: 'user',
        disabledAt: null
      });
      return [{ affectedRows: 1 }, []];
    }
    if (normalized.startsWith('insert into account_profiles')) {
      const record = this.records.get(String(values[0]));
      if (record) record.displayName = String(values[1]);
      return [{ affectedRows: record ? 1 : 0 }, []];
    }
    if (normalized.startsWith('insert into account_roles')) {
      const record = this.records.get(String(values[0]));
      const role = String(values[1]) as AccountRecord['role'];
      if (role === 'owner'
          && [...this.records.values()].some((item) => item.role === 'owner')) {
        throw new Error('duplicate owner');
      }
      if (record) record.role = role;
      return [{ affectedRows: record ? 1 : 0 }, []];
    }
    throw new Error(`Unexpected SQL in test: ${sql}`);
  }

  async getConnection(): Promise<this> {
    return this;
  }

  async beginTransaction(): Promise<void> {
    this.transactionBackup = structuredClone(this.records);
  }

  async commit(): Promise<void> {
    this.transactionBackup = null;
  }

  async rollback(): Promise<void> {
    if (this.transactionBackup) this.records = this.transactionBackup;
    this.transactionBackup = null;
  }

  release(): void {}
}

test('MySQL account repository satisfies the account contract', async () => {
  await accountRepositoryContract(
    new MySqlAccountRepository(new MemoryAccountSqlPool() as unknown as AccountSqlPool)
  );
});

test('account creation requires stable identity fields', async () => {
  const repository = new MySqlAccountRepository(
    new MemoryAccountSqlPool() as unknown as AccountSqlPool
  );
  const invalid = {
    userId: '',
    username: 'listener',
    passwordHash: 'hash',
    displayName: 'Listener',
    role: 'user'
  } satisfies CreateAccountInput;
  await assert.rejects(() => repository.create(invalid), /user id/i);
});

test('MySQL accounts use focused SQL and enforce one owner in schema', async () => {
  const source = await readFile(
    new URL('../src/modules/accounts/mysqlAccountRepository.ts', import.meta.url),
    'utf8'
  );
  assert.doesNotMatch(source, /storage\/store|\.read\(|\.write\(/);

  const schema = schemaStatements.join('\n');
  assert.match(schema, /CREATE TABLE IF NOT EXISTS account_profiles/);
  assert.match(schema, /CREATE TABLE IF NOT EXISTS account_roles/);
  assert.match(schema, /UNIQUE KEY uq_single_owner \(owner_slot\)/);
});
