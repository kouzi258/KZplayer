import assert from 'node:assert/strict';
import { readdirSync, readFileSync, statSync } from 'node:fs';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';
import test from 'node:test';
import { mysqlLimit } from '../src/storage/mysql/mysqlPagination.js';
import { MySqlUploadRepository } from '../src/modules/upload/mysqlUploadRepository.js';
import { MySqlTagProposalRepository } from '../src/modules/tags/mysqlTagProposalRepository.js';
import { MySqlTagRepository } from '../src/modules/tags/mysqlTagRepository.js';
import { MySqlUserSyncRepository } from '../src/modules/sync/mysqlUserSyncRepository.js';

// Regression guard for the pagination path: mysql2 serialises every JavaScript
// number as MySQL DOUBLE, and MySQL 8.0.22+ answers a `LIMIT ?`/`OFFSET ?`
// bound that way with ER_WRONG_ARGUMENTS (errno 1210, "Incorrect arguments to
// mysqld_stmt_execute"). Binding the clause as a string is accepted. These
// tests pin the wire type of every pagination placeholder.

const sourceRoot = fileURLToPath(new URL('../src', import.meta.url));

function walk(dir: string, out: string[] = []): string[] {
  for (const name of readdirSync(dir)) {
    const full = join(dir, name);
    if (statSync(full).isDirectory()) walk(full, out);
    else if (name.endsWith('.ts')) out.push(full);
  }
  return out;
}

interface RecordedCall {
  sql: string;
  values: unknown[];
}

class RecordingPool {
  readonly calls: RecordedCall[] = [];

  async execute(sql: string, values: unknown[] = []): Promise<[unknown, unknown]> {
    this.calls.push({ sql, values });
    return [/current_revision/.test(sql) ? [{ current_revision: 0 }] : [], []];
  }

  async getConnection(): Promise<never> {
    throw new Error('the paginated queries must not open a connection');
  }

  callWithLimit(): RecordedCall {
    const call = this.calls.find((entry) => /limit /.test(entry.sql.toLowerCase()));
    assert.ok(call, `no LIMIT statement was executed; saw ${this.calls.length} call(s)`);
    return call;
  }
}

test('mysqlLimit emits a string so MySQL never sees a DOUBLE in the clause', () => {
  assert.equal(typeof mysqlLimit(100), 'string');
  assert.equal(mysqlLimit(100), '100');
  assert.equal(mysqlLimit(0), '0');
});

test('mysqlLimit clamps the values MySQL would reject outright', () => {
  assert.equal(mysqlLimit(-25), '0');
  assert.equal(mysqlLimit(49.7), '49');
  assert.equal(mysqlLimit(Number.NaN), '0');
  assert.equal(mysqlLimit(Number.POSITIVE_INFINITY), '0');
});

test('the upload review list binds LIMIT and OFFSET as strings', async () => {
  const pool = new RecordingPool();
  const repository = new MySqlUploadRepository(pool as never);

  await repository.listPending(100, 0);

  assert.deepEqual(pool.callWithLimit().values, ['100', '0']);
});

test('the tag proposal list binds LIMIT and OFFSET as strings', async () => {
  const pool = new RecordingPool();
  const repository = new MySqlTagProposalRepository(pool as never);

  await repository.listPending(25, 50);

  assert.deepEqual(pool.callWithLimit().values, ['25', '50']);
});

test('tag assignments keep the tag key typed and the clause paginated', async () => {
  const pool = new RecordingPool();
  const repository = new MySqlTagRepository(pool as never);

  await repository.assignmentsForTag('city-pop', 10, 5);

  assert.deepEqual(pool.callWithLimit().values, ['city-pop', '10', '5']);
});

test('user sync paginates the clause but compares the cursor as a number', async () => {
  const pool = new RecordingPool();
  const repository = new MySqlUserSyncRepository(pool as never);

  await repository.changes('account_1', 7, 49);

  // The cursor is compared against an integer column, which tolerates a DOUBLE;
  // only the LIMIT position is type sensitive, so it must stay a number.
  assert.deepEqual(pool.callWithLimit().values, ['account_1', 7, '50']);
});

test('every MySQL LIMIT placeholder is bound through mysqlLimit', () => {
  const offenders = walk(sourceRoot)
    .filter((file) => !file.includes('sqlite'))
    // The helper documents the clause it exists for, but binds nothing itself.
    .filter((file) => !file.endsWith('mysqlPagination.ts'))
    .filter((file) => /LIMIT \?|OFFSET \?/.test(readFileSync(file, 'utf8')))
    .filter((file) => !readFileSync(file, 'utf8').includes('storage/mysql/mysqlPagination.js'))
    .map((file) => file.slice(sourceRoot.length));

  assert.deepEqual(offenders, [],
    'bind these pagination clauses through mysqlLimit() or MySQL 8.0.22+ rejects them');
});
