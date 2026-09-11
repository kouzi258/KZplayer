import assert from 'node:assert/strict';
import { mkdtemp, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import test from 'node:test';
import Fastify from 'fastify';
import type { MediaCatalog } from '../src/catalog/mediaCatalog.js';
import { adminRoutes } from '../src/modules/admin/adminRoutes.js';
import { LegacyTagProposalRepository } from '../src/modules/tags/legacyTagProposalRepository.js';
import { LegacyTagRepository } from '../src/modules/tags/legacyTagRepository.js';
import { TagCatalogService } from '../src/modules/tags/tagCatalogService.js';
import { TagProposalService } from '../src/modules/tags/tagProposalService.js';
import { tagRoutes } from '../src/modules/tags/tagRoutes.js';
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
  const root = await mkdtemp(join(tmpdir(), 'qtmusic-tag-proposal-routes-'));
  const store = new JsonFileStore(join(root, 'store.json'));
  const tagRepository = new LegacyTagRepository(store);
  await tagRepository.initialize();
  const tagCatalog = new TagCatalogService(tagRepository);
  const uploadRepository = {
    findById: async (uploadId: string) => uploadId === upload.uploadId ? upload : null
  } as Pick<UploadRepository, 'findById'>;
  const catalog = { findById: async () => null } as unknown as MediaCatalog;
  let sequence = 0;
  const tagProposals = new TagProposalService(
    new LegacyTagProposalRepository(store), tagCatalog, uploadRepository, catalog,
    { now: () => '2026-09-11T03:00:00.000Z', nextId: () => `proposal-${++sequence}` }
  );
  const app = Fastify();
  app.decorateRequest('requestIdentity', null);
  app.addHook('onRequest', async (request) => {
    const role = String(request.headers['x-test-role'] ?? 'user');
    const userId = String(request.headers['x-test-user'] ?? `${role}-1`);
    request.requestIdentity = {
      kind: 'account', deviceId: 'device-1', userId, roles: [role]
    } as typeof request.requestIdentity;
  });
  app.decorate('qt', {
    store, catalog, tagCatalog, tagProposals, bootstrap: undefined,
    config: { publicBaseUrl: 'https://music.test' }
  } as unknown as typeof app.qt);
  await app.register(adminRoutes);
  await app.register(tagRoutes);
  await app.ready();
  return {
    app,
    async close() { await app.close(); await rm(root, { recursive: true, force: true }); }
  };
}

test('account submits and reads proposals only for its own upload', async () => {
  const context = await fixture();
  try {
    const submitted = await context.app.inject({
      method: 'POST', url: '/v1/uploads/upl-1/tag-proposals',
      headers: { 'x-test-role': 'user', 'x-test-user': 'user-1' },
      payload: {
        operationId: 'op-1', enteredTitle: '  Jazz ', requestedProminence: 'primary',
        actorId: 'admin-spoof'
      }
    });
    assert.equal(submitted.statusCode, 200);
    assert.equal(submitted.json().payload.proposal.proposerAccountId, 'user-1');
    assert.equal(submitted.json().payload.proposal.state, 'pending');

    const listed = await context.app.inject({
      method: 'GET', url: '/v1/uploads/upl-1/tag-proposals',
      headers: { 'x-test-role': 'user', 'x-test-user': 'user-1' }
    });
    assert.equal(listed.statusCode, 200);
    assert.equal(listed.json().payload.proposals.length, 1);

    const denied = await context.app.inject({
      method: 'GET', url: '/v1/uploads/upl-1/tag-proposals',
      headers: { 'x-test-role': 'user', 'x-test-user': 'user-2' }
    });
    assert.equal(denied.statusCode, 403);
  } finally { await context.close(); }
});

test('administrator lists and reviews proposals while ordinary users are denied', async () => {
  const context = await fixture();
  try {
    const submitted = await context.app.inject({
      method: 'POST', url: '/v1/uploads/upl-1/tag-proposals',
      headers: { 'x-test-role': 'user', 'x-test-user': 'user-1' },
      payload: { operationId: 'op-2', enteredTitle: 'Ambient' }
    });
    const proposalId = submitted.json().payload.proposal.proposalId as string;

    const denied = await context.app.inject({
      method: 'GET', url: '/v1/admin/tag-proposals',
      headers: { 'x-test-role': 'user', 'x-test-user': 'user-1' }
    });
    assert.equal(denied.statusCode, 403);

    const pending = await context.app.inject({
      method: 'GET', url: '/v1/admin/tag-proposals',
      headers: { 'x-test-role': 'admin' }
    });
    assert.equal(pending.statusCode, 200);
    assert.equal(pending.json().payload.proposals[0].proposalId, proposalId);

    const reviewed = await context.app.inject({
      method: 'POST', url: `/v1/admin/tag-proposals/${proposalId}/review`,
      headers: { 'x-test-role': 'owner' },
      payload: { kind: 'accept', prominence: 'secondary', reviewerId: 'spoof' }
    });
    assert.equal(reviewed.statusCode, 200);
    assert.equal(reviewed.json().payload.proposal.state, 'accepted');
    assert.equal(reviewed.json().payload.proposal.reviewerAccountId, 'owner-1');
  } finally { await context.close(); }
});
