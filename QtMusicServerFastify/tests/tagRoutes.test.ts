import assert from 'node:assert/strict';
import { mkdtemp, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import test from 'node:test';
import Fastify from 'fastify';
import type { MediaCatalog } from '../src/catalog/mediaCatalog.js';
import type { CatalogTrack } from '../src/catalog/catalogTypes.js';
import { adminRoutes } from '../src/modules/admin/adminRoutes.js';
import { LegacyTagRepository } from '../src/modules/tags/legacyTagRepository.js';
import { TagCatalogService } from '../src/modules/tags/tagCatalogService.js';
import { tagRoutes } from '../src/modules/tags/tagRoutes.js';
import { TrackTagService } from '../src/modules/tags/trackTagService.js';
import { JsonFileStore } from '../src/storage/jsonStore.js';

const track: CatalogTrack = {
  mediaId: 'song-1', relativePath: 'song-1.mp3', title: 'Blue', artist: 'Alice',
  album: 'First', durationMs: 1000, fileSize: 10, contentType: 'audio/mpeg',
  modifiedMs: 1, lastModified: '2026-09-11T00:00:00.000Z', versionTag: 'v1',
  contentHash: 'hash', quality: 'source', available: true,
  createdAt: '2026-09-11T00:00:00.000Z', updatedAt: '2026-09-11T00:00:00.000Z'
};

async function fixture() {
  const root = await mkdtemp(join(tmpdir(), 'qtmusic-tag-routes-'));
  const store = new JsonFileStore(join(root, 'store.json'));
  const repository = new LegacyTagRepository(store);
  await repository.initialize();
  const catalog = {
    findById: async (mediaId: string) => mediaId === track.mediaId ? track : null,
    findMany: async (mediaIds: readonly string[]) =>
      mediaIds.includes(track.mediaId) ? [track] : []
  } as unknown as MediaCatalog;
  const tagCatalog = new TagCatalogService(repository, {
    now: () => '2026-09-11T01:00:00.000Z'
  });
  const trackTags = new TrackTagService(repository, catalog, {
    now: () => '2026-09-11T01:00:00.000Z'
  });
  const app = Fastify();
  app.decorateRequest('requestIdentity', null);
  app.addHook('onRequest', async (request) => {
    const role = String(request.headers['x-test-role'] ?? 'user');
    request.requestIdentity = {
      kind: 'account', deviceId: 'device-1', userId: `${role}-1`, roles: [role]
    } as typeof request.requestIdentity;
  });
  app.decorate('qt', {
    store, catalog, tagCatalog, trackTags, bootstrap: undefined,
    config: { publicBaseUrl: 'https://music.test' }
  } as unknown as typeof app.qt);
  await app.register(adminRoutes);
  await app.register(tagRoutes);
  await app.ready();
  return {
    app, tagCatalog,
    async close() { await app.close(); await rm(root, { recursive: true, force: true }); }
  };
}

test('tag mutations require owner or administrator and preserve legacy payloads', async () => {
  const context = await fixture();
  try {
    const denied = await context.app.inject({
      method: 'POST', url: '/tags', payload: { title: 'Jazz' },
      headers: { 'x-test-role': 'user' }
    });
    assert.equal(denied.statusCode, 403);

    const created = await context.app.inject({
      method: 'POST', url: '/tags', payload: {
        tag_key: 'jazz', title: 'Jazz', description: 'Improvised music', color: '#123456'
      }, headers: { 'x-test-role': 'admin' }
    });
    assert.equal(created.statusCode, 200);
    assert.deepEqual(created.json().payload.tag, {
      tag_key: 'jazz', title: 'Jazz', description: 'Improvised music', color: '#123456',
      status: 'active', created_at: '2026-09-11T01:00:00.000Z',
      updated_at: '2026-09-11T01:00:00.000Z'
    });

    const linked = await context.app.inject({
      method: 'POST', url: '/media/song-1/tags/jazz',
      payload: { prominence: 'primary', weight: 10 },
      headers: { 'x-test-role': 'owner' }
    });
    assert.equal(linked.statusCode, 200);
    assert.equal(linked.json().payload.link.prominence, 'primary');

    const music = await context.app.inject({ method: 'GET', url: '/tags/jazz/music' });
    assert.equal(music.statusCode, 200);
    assert.equal(music.json().payload.list[0].music_id, 'song-1');
    assert.equal(music.json().payload.list[0].stream_url,
      'https://music.test/media/stream/song-1');

    const listed = await context.app.inject({ method: 'GET', url: '/media/song-1/tags' });
    assert.equal(listed.statusCode, 200);
    assert.equal(listed.json().payload.list[0].tag_key, 'jazz');
    assert.equal(listed.json().payload.list[0].prominence, 'primary');

    const deleteDenied = await context.app.inject({
      method: 'DELETE', url: '/media/song-1/tags/jazz',
      headers: { 'x-test-role': 'user' }
    });
    assert.equal(deleteDenied.statusCode, 403);
  } finally { await context.close(); }
});

test('public tag listing omits disabled tags and primary overflow is a conflict', async () => {
  const context = await fixture();
  try {
    await context.tagCatalog.createOrUpdate({
      tagKey: 'disabled', title: 'Disabled', actorId: 'admin-1'
    });
    await context.tagCatalog.disable('disabled', 'admin-1');
    for (const tagKey of ['one', 'two', 'three', 'four']) {
      await context.tagCatalog.createOrUpdate({ tagKey, title: tagKey, actorId: 'admin-1' });
    }
    const list = await context.app.inject({ method: 'GET', url: '/tags' });
    assert.equal(list.statusCode, 200);
    assert.equal(list.json().payload.list.some((row: { tag_key: string }) =>
      row.tag_key === 'disabled'), false);

    for (const tagKey of ['one', 'two', 'three']) {
      const reply = await context.app.inject({
        method: 'POST', url: `/media/song-1/tags/${tagKey}`,
        payload: { prominence: 'primary' }, headers: { 'x-test-role': 'owner' }
      });
      assert.equal(reply.statusCode, 200);
    }
    const conflict = await context.app.inject({
      method: 'POST', url: '/media/song-1/tags/four',
      payload: { prominence: 'primary' }, headers: { 'x-test-role': 'owner' }
    });
    assert.equal(conflict.statusCode, 409);
    assert.equal(conflict.json().payload.error_code, 'too_many_primary_tags');
  } finally { await context.close(); }
});

test('administrator status advertises governed tag capability', async () => {
  const context = await fixture();
  try {
    const response = await context.app.inject({
      method: 'GET', url: '/v1/admin/status', headers: { 'x-test-role': 'admin' }
    });
    assert.equal(response.statusCode, 200);
    assert.ok(response.json().payload.capabilities.includes('tag-admin'));
  } finally { await context.close(); }
});
