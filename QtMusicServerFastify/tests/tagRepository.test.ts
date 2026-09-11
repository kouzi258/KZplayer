import assert from 'node:assert/strict';
import { mkdtemp, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import test from 'node:test';
import { LegacyTagRepository } from '../src/modules/tags/legacyTagRepository.js';
import { MySqlTagRepository } from '../src/modules/tags/mysqlTagRepository.js';
import type {
  TagRepository,
  TagSqlPool
} from '../src/modules/tags/tagRepository.js';
import { TagDomainError, type CanonicalTag } from '../src/modules/tags/tagTypes.js';
import { JsonFileStore } from '../src/storage/jsonStore.js';
import { schemaStatements } from '../src/storage/mysql/schema.js';
import type {
  InboxMessage,
  MusicTagRecord,
  TagAliasRecord,
  TagProposalRecord,
  TagRecord
} from '../src/storage/types.js';

const tagRow: TagRecord = {
  tagKey: 'electronic-pop',
  title: 'Electronic Pop',
  normalizedTitle: 'electronic pop',
  description: 'Electronic pop music',
  color: '#5271ff',
  status: 'active',
  createdByAccountId: 'admin-1',
  mergedIntoTagKey: '',
  createdAt: '2026-09-11T01:00:00.000Z',
  updatedAt: '2026-09-11T01:00:00.000Z'
};

const primaryAssignmentRow: MusicTagRecord = {
  musicId: 'song-1',
  tagKey: tagRow.tagKey,
  prominence: 'primary',
  weight: 10,
  source: 'administrator',
  createdAt: '2026-09-11T01:00:00.000Z',
  updatedAt: '2026-09-11T01:00:00.000Z'
};

const aliasRow: TagAliasRecord = {
  aliasNormalized: 'electropop',
  tagKey: tagRow.tagKey,
  displayTitle: 'Electropop',
  createdByAccountId: 'admin-1',
  createdAt: '2026-09-11T01:00:00.000Z'
};

const proposalRow: TagProposalRecord = {
  proposalId: 'proposal-1',
  operationId: 'operation-1',
  proposerAccountId: 'user-1',
  uploadId: 'upload-1',
  musicId: '',
  enteredTitle: 'Synth Pop',
  normalizedTitle: 'synth pop',
  requestedProminence: 'secondary',
  state: 'pending',
  resolvedTagKey: '',
  reviewerAccountId: '',
  reason: '',
  createdAt: '2026-09-11T01:00:00.000Z',
  updatedAt: '2026-09-11T01:00:00.000Z'
};

const messageRow: InboxMessage = {
  messageId: 'message-1',
  sender: 'system',
  subject: 'Unrelated update',
  body: 'Preserve tag records.',
  category: 'notice',
  recipientScope: 'private',
  recipientUserId: 'user-1',
  payload: {},
  expireAt: '',
  createdAt: '2026-09-11T01:00:00.000Z'
};

test('MySQL schema contains governed tag storage', () => {
  const schema = schemaStatements.join('\n');
  assert.match(schema, /normalized_title/i);
  assert.match(schema, /prominence ENUM\('primary',\s*'secondary'\)/i);
  assert.match(schema, /CREATE TABLE IF NOT EXISTS tag_aliases/i);
  assert.match(schema, /CREATE TABLE IF NOT EXISTS tag_proposals/i);
  assert.match(schema, /UNIQUE KEY uq_tag_proposal_operation/i);
});

test('JSON store preserves governed tag records across unrelated updates', async () => {
  const root = await mkdtemp(join(tmpdir(), 'qtmusic-tags-'));
  const store = new JsonFileStore(join(root, 'store.json'));
  try {
    await store.update((data) => {
      data.tags.push(tagRow);
      data.musicTags.push(primaryAssignmentRow);
      data.tagAliases.push(aliasRow);
      data.tagProposals.push(proposalRow);
    });
    await store.update((data) => {
      data.inbox.push(messageRow);
    });

    const saved = await store.read();
    assert.deepEqual(saved.tags, [tagRow]);
    assert.deepEqual(saved.musicTags, [primaryAssignmentRow]);
    assert.deepEqual(saved.tagAliases, [aliasRow]);
    assert.deepEqual(saved.tagProposals, [proposalRow]);
  } finally {
    await rm(root, { recursive: true, force: true });
  }
});

function canonical(tagKey: string, title = tagKey): CanonicalTag {
  return {
    tagKey,
    title,
    normalizedTitle: title.toLowerCase(),
    description: '',
    color: '',
    status: 'active',
    createdByAccountId: 'admin-1',
    mergedIntoTagKey: '',
    createdAt: '2026-09-11T02:00:00.000Z',
    updatedAt: '2026-09-11T02:00:00.000Z'
  };
}

async function assignmentContract(repository: TagRepository): Promise<void> {
  await repository.initialize();
  for (const key of ['one', 'two', 'three', 'four']) {
    await repository.saveTag(canonical(key));
  }
  for (const key of ['one', 'two', 'three']) {
    await repository.setAssignment({
      musicId: 'song-1', tagKey: key, prominence: 'primary', weight: 1,
      source: 'administrator', createdAt: '2026-09-11T02:00:00.000Z',
      updatedAt: '2026-09-11T02:00:00.000Z'
    });
  }
  await assert.rejects(
    repository.setAssignment({
      musicId: 'song-1', tagKey: 'four', prominence: 'primary', weight: 1,
      source: 'administrator', createdAt: '2026-09-11T02:00:00.000Z',
      updatedAt: '2026-09-11T02:00:00.000Z'
    }),
    (error) => error instanceof TagDomainError
      && error.code === 'too_many_primary_tags'
      && error.httpStatus === 409
  );
  await repository.setAssignment({
    musicId: 'song-1', tagKey: 'one', prominence: 'primary', weight: 9,
    source: 'administrator', createdAt: '2026-09-11T02:00:00.000Z',
    updatedAt: '2026-09-11T03:00:00.000Z'
  });
  assert.equal((await repository.assignmentsForSong('song-1')).length, 3);
  await repository.removeAssignment('song-1', 'three');
  assert.deepEqual(
    (await repository.assignmentsForSong('song-1')).map((row) => row.tagKey).sort(),
    ['one', 'two']
  );
}

test('legacy tag repository enforces assignment contract and migrates weights', async () => {
  const root = await mkdtemp(join(tmpdir(), 'qtmusic-tag-contract-'));
  const store = new JsonFileStore(join(root, 'store.json'));
  try {
    await assignmentContract(new LegacyTagRepository(store));
  } finally {
    await rm(root, { recursive: true, force: true });
  }
});

class RecordingTagSqlPool {
  statements: string[] = [];
  began = 0;
  committed = 0;
  rolledBack = 0;
  released = 0;

  constructor(private readonly primaryCount: number) {}

  async execute(sql: string): Promise<[unknown, unknown]> {
    const normalized = sql.replace(/\s+/g, ' ').trim().toLowerCase();
    this.statements.push(normalized);
    if (normalized.includes('get_lock')) return [[{ acquired: 1 }], []];
    if (normalized.includes('release_lock')) return [[{ released: 1 }], []];
    if (normalized.includes('from tags') && normalized.includes('for update')) {
      return [[{
        tag_key: 'four', title: 'four', normalized_title: 'four',
        description: '', color: '', status: 'active', created_by_account_id: 'admin-1',
        merged_into_tag_key: '', created_at: '2026-09-11 02:00:00.000',
        updated_at: '2026-09-11 02:00:00.000'
      }], []];
    }
    if (normalized.includes('from song_tags') && normalized.includes('for update')) {
      return [Array.from({ length: this.primaryCount }, (_, index) => ({
        music_id: 'song-1', tag_key: `existing-${index}`, prominence: 'primary',
        weight: 1, source: 'administrator', created_at: '2026-09-11 02:00:00.000',
        updated_at: '2026-09-11 02:00:00.000'
      })), []];
    }
    if (normalized.startsWith('insert into song_tags')) {
      return [{ affectedRows: 1 }, []];
    }
    throw new Error(`Unexpected SQL: ${sql}`);
  }

  async getConnection(): Promise<this> { return this; }
  async beginTransaction(): Promise<void> { this.began += 1; }
  async commit(): Promise<void> { this.committed += 1; }
  async rollback(): Promise<void> { this.rolledBack += 1; }
  release(): void { this.released += 1; }
}

test('MySQL assignment uses a per-song lock and commits below the primary limit', async () => {
  const pool = new RecordingTagSqlPool(2);
  const repository = new MySqlTagRepository(pool as unknown as TagSqlPool);
  await repository.setAssignment({
    musicId: 'song-1', tagKey: 'four', prominence: 'primary', weight: 4,
    source: 'administrator', createdAt: '2026-09-11T02:00:00.000Z',
    updatedAt: '2026-09-11T02:00:00.000Z'
  });
  assert.equal(pool.began, 1);
  assert.equal(pool.committed, 1);
  assert.equal(pool.rolledBack, 0);
  assert.equal(pool.released, 1);
  assert.ok(pool.statements.some((sql) => sql.includes('get_lock')));
  assert.ok(pool.statements.some((sql) => sql.includes('for update')));
  assert.ok(pool.statements.some((sql) => sql.startsWith('insert into song_tags')));
});

test('MySQL assignment rolls back a fourth primary tag', async () => {
  const pool = new RecordingTagSqlPool(3);
  const repository = new MySqlTagRepository(pool as unknown as TagSqlPool);
  await assert.rejects(
    repository.setAssignment({
      musicId: 'song-1', tagKey: 'four', prominence: 'primary', weight: 4,
      source: 'administrator', createdAt: '2026-09-11T02:00:00.000Z',
      updatedAt: '2026-09-11T02:00:00.000Z'
    }),
    (error) => error instanceof TagDomainError && error.code === 'too_many_primary_tags'
  );
  assert.equal(pool.committed, 0);
  assert.equal(pool.rolledBack, 1);
  assert.equal(pool.released, 1);
});
