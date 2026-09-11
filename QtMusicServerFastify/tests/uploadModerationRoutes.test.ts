import assert from 'node:assert/strict';
import Fastify from 'fastify';
import { mkdir, readFile, rm, writeFile } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { mkdtemp } from 'node:fs/promises';
import test from 'node:test';
import { DefaultMediaCatalog } from '../src/catalog/mediaCatalog.js';
import { MediaCatalogScanner } from '../src/catalog/mediaCatalogScanner.js';
import { SqliteMediaCatalogRepository } from '../src/catalog/sqlite/sqliteMediaCatalogRepository.js';
import { adminRoutes } from '../src/modules/admin/adminRoutes.js';
import { InboxService } from '../src/modules/inbox/inboxService.js';
import { LegacyUploadRepository } from '../src/modules/upload/legacyUploadRepository.js';
import { UploadModerationService } from '../src/modules/upload/uploadModerationService.js';
import type { UploadRecord } from '../src/modules/upload/uploadTypes.js';
import { JsonFileStore } from '../src/storage/jsonStore.js';

async function fixture() {
  const root = await mkdtemp(join(tmpdir(), 'qtmusic-upload-review-'));
  const uploadDir = join(root, 'uploads');
  const musicDir = join(root, 'music');
  await mkdir(uploadDir, { recursive: true });
  await mkdir(musicDir, { recursive: true });
  const store = new JsonFileStore(join(root, 'store.json'));
  const uploads = new LegacyUploadRepository(store);
  const catalog = new DefaultMediaCatalog(
    new SqliteMediaCatalogRepository(join(root, 'catalog.db')),
    new MediaCatalogScanner(musicDir),
    60_000
  );
  await catalog.initialize();
  let grantSequence = 0;
  let nowMs = Date.parse('2026-09-09T12:00:00.000Z');
  const moderation = new UploadModerationService(
    uploads, catalog, new InboxService(store), { uploadDir, musicDir }, {
      now: () => new Date(nowMs),
      nextGrant: () => `grant-${++grantSequence}`
    }
  );
  const app = Fastify();
  app.decorateRequest('requestIdentity', null);
  app.addHook('onRequest', async (request) => {
    const role = String(request.headers['x-test-role'] ?? 'user');
    request.requestIdentity = {
      kind: 'account', deviceId: 'device-1', userId: `${role}-1`, roles: [role]
    } as typeof request.requestIdentity;
  });
  app.decorate('qt', {
    uploadModeration: moderation,
    bootstrap: undefined,
    accounts: { list: async () => [] },
    devices: { list: async () => [], revoke: async () => false }
  } as unknown as typeof app.qt);
  await app.register(adminRoutes);
  await app.ready();

  async function seed(uploadId: string, fileName = `${uploadId}.mp3`) {
    const storedName = `${uploadId}.mp3`;
    const bytes = Buffer.from(`audio-${uploadId}`);
    await writeFile(join(uploadDir, storedName), bytes);
    const createdAt = '2026-09-09T10:00:00.000Z';
    const row: UploadRecord = {
      uploadId, userId: 'uploader-1', username: 'alice', originalName: fileName,
      storedName, size: bytes.length, status: 'pending_review', createdAt,
      updatedAt: createdAt, reviewerUserId: '', reviewDetail: '', publishedMediaId: ''
    };
    await uploads.create(row);
    return { row, bytes };
  }

  return {
    root, uploadDir, musicDir, store, uploads, catalog, moderation, app, seed,
    advance(ms: number) { nowMs += ms; },
    async close() { await app.close(); await catalog.close(); await rm(root, { recursive: true, force: true }); }
  };
}

test('upload review routes require owner or admin and advertise registered capabilities', async () => {
  const context = await fixture();
  try {
    await context.seed('upl-list');
    const denied = await context.app.inject({ method: 'GET', url: '/v1/admin/uploads' });
    assert.equal(denied.statusCode, 403);
    const listed = await context.app.inject({
      method: 'GET', url: '/v1/admin/uploads', headers: { 'x-test-role': 'owner' }
    });
    assert.equal(listed.statusCode, 200);
    assert.equal(listed.json().payload.uploads[0].uploadId, 'upl-list');
    const status = await context.app.inject({
      method: 'GET', url: '/v1/admin/status', headers: { 'x-test-role': 'admin' }
    });
    const capabilities = status.json().payload.capabilities as string[];
    for (const capability of ['upload-review', 'upload-preview', 'inbox-send']) {
      assert.ok(capabilities.includes(capability));
    }
  } finally { await context.close(); }
});

test('preview grants are scoped, expire, and never expose a filesystem path', async () => {
  const context = await fixture();
  try {
    const { bytes } = await context.seed('upl-preview');
    const grantReply = await context.app.inject({
      method: 'POST', url: '/v1/admin/uploads/upl-preview/preview-grant',
      headers: { 'x-test-role': 'owner' }
    });
    assert.equal(grantReply.statusCode, 200);
    const payload = grantReply.json().payload;
    assert.equal(JSON.stringify(payload).includes(context.root), false);
    const preview = await context.app.inject({
      method: 'GET',
      url: `/v1/admin/uploads/upl-preview/preview?grant=${payload.grant}`
    });
    assert.equal(preview.statusCode, 200);
    assert.deepEqual(preview.rawPayload, bytes);
    const wrong = await context.app.inject({
      method: 'GET',
      url: `/v1/admin/uploads/another/preview?grant=${payload.grant}`,
      headers: { 'x-test-role': 'owner' }
    });
    assert.equal(wrong.statusCode, 403);
    context.advance(5 * 60_000 + 1);
    const expired = await context.app.inject({
      method: 'GET',
      url: `/v1/admin/uploads/upl-preview/preview?grant=${payload.grant}`,
      headers: { 'x-test-role': 'owner' }
    });
    assert.equal(expired.statusCode, 403);
  } finally { await context.close(); }
});

test('approval publishes into the catalog and sends one idempotent result message', async () => {
  const context = await fixture();
  try {
    const { bytes } = await context.seed('upl-approve', 'Alice - Blue.mp3');
    const request = {
      method: 'POST' as const, url: '/v1/admin/uploads/upl-approve/approve',
      headers: { 'x-test-role': 'owner' }, payload: { operationId: 'op-approve' }
    };
    const approved = await context.app.inject(request);
    assert.equal(approved.statusCode, 200);
    assert.equal(approved.json().payload.status, 'approved');
    const repeated = await context.app.inject(request);
    assert.equal(repeated.statusCode, 200);
    assert.deepEqual(repeated.json().payload, approved.json().payload);
    const row = await context.uploads.findById('upl-approve');
    assert.equal(row?.status, 'approved');
    const track = await context.catalog.findById(row?.publishedMediaId ?? '');
    assert.ok(track?.available);
    assert.deepEqual(await readFile(join(context.musicDir, track.relativePath)), bytes);
    const messages = (await context.store.inbox()).filter((item) =>
      item.category === 'upload_approved');
    assert.equal(messages.length, 1);
  } finally { await context.close(); }
});

test('concurrent approve and reject has one winner and rejection deletes quarantine bytes', async () => {
  const context = await fixture();
  try {
    await context.seed('upl-race');
    const [approve, reject] = await Promise.all([
      context.app.inject({
        method: 'POST', url: '/v1/admin/uploads/upl-race/approve',
        headers: { 'x-test-role': 'owner' }, payload: { operationId: 'op-a' }
      }),
      context.app.inject({
        method: 'POST', url: '/v1/admin/uploads/upl-race/reject',
        headers: { 'x-test-role': 'admin' },
        payload: { operationId: 'op-r', reason: 'metadata is invalid' }
      })
    ]);
    assert.deepEqual([approve.statusCode, reject.statusCode].sort(), [200, 409]);

    await context.seed('upl-reject');
    const rejected = await context.app.inject({
      method: 'POST', url: '/v1/admin/uploads/upl-reject/reject',
      headers: { 'x-test-role': 'admin' },
      payload: { operationId: 'op-reject', reason: 'copyright mismatch' }
    });
    assert.equal(rejected.statusCode, 200);
    assert.equal((await context.uploads.findById('upl-reject'))?.status, 'rejected');
    await assert.rejects(readFile(join(context.uploadDir, 'upl-reject.mp3')));
    const messages = (await context.store.inbox()).filter((item) =>
      item.category === 'upload_rejected' && item.payload.uploadId === 'upl-reject');
    assert.equal(messages.length, 1);
    assert.match(messages[0]?.body ?? '', /copyright mismatch/);
  } finally { await context.close(); }
});

test('failed publication rolls back quarantine bytes and can be retried', async () => {
  const context = await fixture();
  try {
    const { bytes } = await context.seed('upl-retry');
    const failingCatalog = {
      reconcile: async () => { throw new Error('catalog unavailable'); }
    } as unknown as typeof context.catalog;
    const failing = new UploadModerationService(
      context.uploads, failingCatalog, new InboxService(context.store),
      { uploadDir: context.uploadDir, musicDir: context.musicDir },
      { now: () => new Date('2026-09-09T12:00:00.000Z'), nextGrant: () => 'unused' }
    );
    const failed = await failing.approve('upl-retry', 'op-failed', 'owner-1');
    assert.equal(failed.status, 'publishing_failed');
    assert.deepEqual(await readFile(join(context.uploadDir, 'upl-retry.mp3')), bytes);
    const retried = await context.moderation.retry('upl-retry', 'op-retry', 'owner-1');
    assert.equal(retried.status, 'approved');
  } finally { await context.close(); }
});

test('rejection requires a reason and persists rejecting_failed after deletion failure', async () => {
  const context = await fixture();
  try {
    await context.seed('upl-reason');
    const invalid = await context.app.inject({
      method: 'POST', url: '/v1/admin/uploads/upl-reason/reject',
      headers: { 'x-test-role': 'owner' },
      payload: { operationId: 'op-no-reason', reason: '  ' }
    });
    assert.equal(invalid.statusCode, 400);
    assert.equal((await context.uploads.findById('upl-reason'))?.status, 'pending_review');

    const createdAt = '2026-09-09T10:00:00.000Z';
    await context.uploads.create({
      uploadId: 'upl-corrupt', userId: 'uploader-1', username: 'alice',
      originalName: 'bad.mp3', storedName: '../outside.mp3', size: 1,
      status: 'pending_review', createdAt, updatedAt: createdAt,
      reviewerUserId: '', reviewDetail: '', publishedMediaId: ''
    });
    const failed = await context.moderation.reject(
      'upl-corrupt', 'op-corrupt', 'owner-1', 'invalid upload');
    assert.equal(failed.status, 'rejecting_failed');
    assert.equal((await context.uploads.findById('upl-corrupt'))?.status, 'rejecting_failed');
  } finally { await context.close(); }
});
