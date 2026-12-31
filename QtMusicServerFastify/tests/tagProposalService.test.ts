import assert from 'node:assert/strict';
import { mkdtemp, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import test from 'node:test';
import type { MediaCatalog } from '../src/catalog/mediaCatalog.js';
import { LegacyTagProposalRepository } from '../src/modules/tags/legacyTagProposalRepository.js';
import { MySqlTagProposalRepository } from '../src/modules/tags/mysqlTagProposalRepository.js';
import type { TagProposalSqlPool } from '../src/modules/tags/tagProposalRepository.js';
import { LegacyTagRepository } from '../src/modules/tags/legacyTagRepository.js';
import { TagCatalogService } from '../src/modules/tags/tagCatalogService.js';
import { TagProposalService } from '../src/modules/tags/tagProposalService.js';
import { TagDomainError } from '../src/modules/tags/tagTypes.js';
import type { UploadRepository } from '../src/modules/upload/uploadRepository.js';
import type { UploadRecord } from '../src/modules/upload/uploadTypes.js';
import { JsonFileStore } from '../src/storage/jsonStore.js';

const upload: UploadRecord = {
  uploadId: 'upl-1', userId: 'user-1', username: 'alice', originalName: 'song.mp3',
  storedName: 'upl-1.mp3', size: 10, status: 'pending_review',
  createdAt: '2026-09-11T01:00:00.000Z', updatedAt: '2026-09-11T01:00:00.000Z',
  reviewerUserId: '', reviewDetail: '', publishedMediaId: ''
};

async function fixture() {
  const root = await mkdtemp(join(tmpdir(), 'qtmusic-tag-proposal-'));
  const store = new JsonFileStore(join(root, 'store.json'));
  const tags = new LegacyTagRepository(store);
  await tags.initialize();
  const catalog = new TagCatalogService(tags, {
    now: () => '2026-09-11T02:00:00.000Z'
  });
  const uploads = {
    findById: async (uploadId: string) => uploadId === upload.uploadId ? upload : null
  } as Pick<UploadRepository, 'findById'>;
  const media = {
    findById: async (mediaId: string) => mediaId === 'song-1' ? { mediaId } : null
  } as unknown as MediaCatalog;
  let sequence = 0;
  const proposals = new LegacyTagProposalRepository(store);
  const service = new TagProposalService(proposals, catalog, uploads, media, {
    now: () => '2026-09-11T03:00:00.000Z',
    nextId: () => `proposal-${++sequence}`
  });
  return {
    root, store, catalog, service,
    async close() { await rm(root, { recursive: true, force: true }); }
  };
}

test('submission normalizes without publishing and replays the same operation', async () => {
  const context = await fixture();
  try {
    const input = {
      actorId: 'user-1', operationId: 'op-1', uploadId: 'upl-1',
      enteredTitle: '  Ｊａｚｚ ', requestedProminence: 'primary' as const
    };
    const first = await context.service.submit(input);
    assert.equal(first.normalizedTitle, 'jazz');
    assert.equal(first.state, 'pending');
    assert.equal(first.resolvedTagKey, '');
    assert.deepEqual(await context.catalog.list(), []);
    assert.equal((await context.service.submit(input)).proposalId, first.proposalId);
    await assert.rejects(
      context.service.submit({ ...input, enteredTitle: 'Rock' }),
      (error) => error instanceof TagDomainError
        && error.code === 'proposal_operation_conflict'
    );
  } finally { await context.close(); }
});

test('submission records an existing canonical match but waits for review', async () => {
  const context = await fixture();
  try {
    const canonical = await context.catalog.createOrUpdate({
      tagKey: 'jazz', title: 'Jazz', actorId: 'admin-1'
    });
    const proposal = await context.service.submit({
      actorId: 'user-1', operationId: 'op-existing', uploadId: 'upl-1',
      enteredTitle: 'Ｊａｚｚ', requestedProminence: 'secondary'
    });
    assert.equal(proposal.state, 'pending');
    assert.equal(proposal.resolvedTagKey, canonical.tagKey);
  } finally { await context.close(); }
});

test('review accepts, merges, and rejects proposals with idempotent outcomes', async () => {
  const context = await fixture();
  try {
    const accepted = await context.service.submit({
      actorId: 'user-1', operationId: 'op-accept', uploadId: 'upl-1',
      enteredTitle: 'Ambient', requestedProminence: 'primary'
    });
    const acceptedResult = await context.service.review({
      proposalId: accepted.proposalId, reviewerId: 'admin-1',
      decision: { kind: 'accept' }
    });
    assert.equal(acceptedResult.state, 'accepted');
    assert.ok(acceptedResult.resolvedTagKey);
    assert.equal((await context.catalog.list()).some((tag) => tag.title === 'Ambient'), true);
    assert.deepEqual(await context.service.review({
      proposalId: accepted.proposalId, reviewerId: 'admin-1',
      decision: { kind: 'accept' }
    }), acceptedResult);

    await context.catalog.createOrUpdate({ tagKey: 'jazz', title: 'Jazz', actorId: 'admin-1' });
    const merged = await context.service.submit({
      actorId: 'user-1', operationId: 'op-merge', uploadId: 'upl-1',
      enteredTitle: 'Jazz music', requestedProminence: 'secondary'
    });
    assert.equal((await context.service.review({
      proposalId: merged.proposalId, reviewerId: 'admin-1',
      decision: { kind: 'merge', targetTagKey: 'jazz', prominence: 'primary' }
    })).state, 'merged');

    const rejected = await context.service.submit({
      actorId: 'user-1', operationId: 'op-reject', uploadId: 'upl-1',
      enteredTitle: 'Wrong', requestedProminence: 'secondary'
    });
    const rejectedResult = await context.service.review({
      proposalId: rejected.proposalId, reviewerId: 'admin-1',
      decision: { kind: 'reject', reason: 'not a useful category' }
    });
    assert.equal(rejectedResult.state, 'rejected');
    assert.equal((await context.service.pending(20, 0)).length, 0);
  } finally { await context.close(); }
});

test('submission verifies ownership and exactly one target', async () => {
  const context = await fixture();
  try {
    await assert.rejects(context.service.submit({
      actorId: 'other-user', operationId: 'op-owner', uploadId: 'upl-1',
      enteredTitle: 'Jazz', requestedProminence: 'secondary'
    }), (error) => error instanceof TagDomainError && error.code === 'proposal_forbidden');
    await assert.rejects(context.service.submit({
      actorId: 'user-1', operationId: 'op-target', uploadId: 'upl-1', musicId: 'song-1',
      enteredTitle: 'Jazz', requestedProminence: 'secondary'
    }), (error) => error instanceof TagDomainError && error.code === 'invalid_proposal_target');
  } finally { await context.close(); }
});

test('MySQL proposal review uses a pending-only conditional transition', async () => {
  const queries: string[] = [];
  const row: Record<string, unknown> = {
    proposal_id: 'proposal-1', operation_id: 'op-1', proposer_account_id: 'user-1',
    upload_id: 'upl-1', music_id: '', entered_title: 'Jazz', normalized_title: 'jazz',
    requested_prominence: 'secondary', state: 'pending', resolved_tag_key: '',
    reviewer_account_id: '', reason: '', created_at: '2026-09-11T01:00:00.000Z',
    updated_at: '2026-09-11T01:00:00.000Z'
  };
  const pool: TagProposalSqlPool = {
    async execute(sql, values = []) {
      queries.push(sql.replace(/\s+/g, ' ').trim());
      if (/^INSERT INTO tag_proposals/.test(sql.trim())) return [{ affectedRows: 1 }, []];
      if (/^UPDATE tag_proposals/.test(sql.trim())) {
        assert.ok(Array.isArray(values), 'review uses positional SQL parameters');
        assert.equal(values.length, 7);
        row.state = values[0];
        row.resolved_tag_key = values[1];
        row.requested_prominence = values[2];
        row.reviewer_account_id = values[3];
        row.reason = values[4];
        row.updated_at = values[5];
        return [{ affectedRows: 1 }, []];
      }
      if (/WHERE proposal_id = \?/.test(sql)) return [[{ ...row }], []];
      return [[], []];
    }
  };
  const repository = new MySqlTagProposalRepository(pool);
  await repository.create({
    proposalId: 'proposal-1', operationId: 'op-1', proposerAccountId: 'user-1',
    uploadId: 'upl-1', musicId: '', enteredTitle: 'Jazz', normalizedTitle: 'jazz',
    requestedProminence: 'secondary', state: 'pending', resolvedTagKey: '',
    reviewerAccountId: '', reason: '', createdAt: '2026-09-11T01:00:00.000Z',
    updatedAt: '2026-09-11T01:00:00.000Z'
  });
  const resolved = await repository.resolve({
    proposalId: 'proposal-1', state: 'accepted', resolvedTagKey: 'jazz',
    requestedProminence: 'primary', reviewerAccountId: 'admin-1', reason: '',
    updatedAt: '2026-09-11T02:00:00.000Z'
  });
  assert.equal(resolved.state, 'accepted');
  assert.equal(resolved.requestedProminence, 'primary');
  assert.ok(queries.some((sql) => /WHERE proposal_id = \? AND state = 'pending'/.test(sql)));
});
