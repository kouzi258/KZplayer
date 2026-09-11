import assert from 'node:assert/strict';
import { mkdtemp, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import test from 'node:test';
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
