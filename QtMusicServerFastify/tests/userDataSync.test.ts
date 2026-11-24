import assert from 'node:assert/strict';
import { mkdtemp, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import test from 'node:test';
import { buildApp } from '../src/app.js';
import { hashPassword } from '../src/security/passwordHasher.js';
import { pairTestDevice } from './testDevice.js';
import { LegacyUserSyncRepository } from '../src/modules/sync/legacyUserSyncRepository.js';
import { UserSyncService } from '../src/modules/sync/userSyncService.js';
import type { Store } from '../src/storage/store.js';
import type { DatabaseShape } from '../src/storage/types.js';

async function fixture() {
  const root = await mkdtemp(join(tmpdir(), 'qtmusic-user-sync-'));
  const previous = new Map<string, string | undefined>();
  for (const [name, value] of Object.entries({
    QTMUSIC_DATA_DIR: root,
    QTMUSIC_STORAGE_DRIVER: 'json',
    QTMUSIC_CATALOG_RESCAN_SECONDS: '3600'
  })) {
    previous.set(name, process.env[name]);
    process.env[name] = value;
  }
  const runtime = await buildApp();
  for (const username of ['alice', 'other']) {
    await runtime.accounts.create({
      userId: `account-${username}`,
      username,
      passwordHash: await hashPassword('secret'),
      displayName: username,
      role: 'user'
    });
  }
  await runtime.app.qt.store.update((data) => {
    const common = {
      sender: 'system', body: 'body', category: 'notice', payload: {},
      expireAt: '', createdAt: new Date().toISOString()
    };
    data.inbox.push(
      { ...common, messageId: 'alice-message', subject: 'Alice',
        recipientScope: 'private', recipientUserId: 'account-alice' },
      { ...common, messageId: 'other-message', subject: 'Other',
        recipientScope: 'private', recipientUserId: 'account-other' },
      { ...common, messageId: 'broadcast-message', subject: 'Broadcast',
        recipientScope: 'broadcast', recipientUserId: '' }
    );
  });
  return {
    ...runtime,
    async close() {
      await runtime.app.close();
      for (const [name, value] of previous) {
        if (value === undefined) delete process.env[name];
        else process.env[name] = value;
      }
      await rm(root, { recursive: true, force: true });
    }
  };
}

async function login(
  runtime: Awaited<ReturnType<typeof fixture>>,
  username: string,
  deviceId: string
) {
  const device = await pairTestDevice(runtime.app, runtime.pairing, deviceId);
  const response = await runtime.app.inject({
    method: 'POST', url: '/v1/session/login',
    headers: { authorization: device }, payload: { username, password: 'secret' }
  });
  assert.equal(response.statusCode, 200);
  return String(response.json().payload.accessToken);
}

function headers(token: string) {
  return { authorization: `Bearer ${token}` };
}

test('inbox pages every visible message with stable cursors and filters before limiting', async () => {
  const runtime = await fixture();
  try {
    const token = await login(runtime, 'alice', 'device-paging');
    const createdAt = '2026-01-01T00:00:00.000Z';
    const message = (messageId: string) => ({
      messageId, sender: 'system', subject: messageId, body: 'body', category: 'notice',
      recipientScope: 'private' as const, recipientUserId: 'account-alice',
      payload: {}, expireAt: '', createdAt
    });
    const ids = Array.from({ length: 205 }, (_, index) => `page-${String(index).padStart(3, '0')}`);
    await runtime.app.qt.store.update((data) => {
      data.inbox = ids.map(message);
      data.inbox.push(
        { ...message('zz-expired'), expireAt: '2020-01-01T00:00:00.000Z' },
        { ...message('zz-foreign'), recipientUserId: 'account-other' },
        message('zz-deleted')
      );
    });
    await mutate(runtime, token, [{
      mutationId: 'delete-paging-head', entity: 'inboxState', operation: 'set',
      entityId: 'zz-deleted', baseRevision: 0,
      payload: { readAtMs: null, archivedAtMs: null, deletedAtMs: Date.now() }
    }]);
    const first = await runtime.app.inject({ method: 'GET', url: '/v1/inbox?limit=200', headers: headers(token) });
    assert.equal(first.statusCode, 200, first.body);
    const page = first.json().payload;
    assert.equal(page.items.length, 200);
    assert.equal(page.hasMore, true);
    assert.ok(page.nextBefore);
    // A new arrival between pages must not shift the remaining page boundary.
    await runtime.app.qt.store.update((data) => {
      data.inbox.push({ ...message('zz-new-arrival'), createdAt: '2026-01-02T00:00:00.000Z' });
    });
    const second = await runtime.app.inject({
      method: 'GET', url: `/v1/inbox?limit=200&before=${encodeURIComponent(page.nextBefore)}`,
      headers: headers(token)
    });
    assert.equal(second.statusCode, 200, second.body);
    assert.equal(second.json().payload.hasMore, false);
    assert.equal(second.json().payload.nextBefore, '');
    const received = [...page.items, ...second.json().payload.items].map((item: { messageId: string }) => item.messageId);
    assert.deepEqual(received, ids.reverse());
    const malformed = await runtime.app.inject({
      method: 'GET', url: '/v1/inbox?before=not-a-cursor', headers: headers(token)
    });
    assert.equal(malformed.statusCode, 400);
    const foreign = await login(runtime, 'other', 'device-paging-other');
    const isolated = await runtime.app.inject({
      method: 'GET', url: '/v1/inbox?limit=200', headers: headers(foreign)
    });
    assert.deepEqual(isolated.json().payload.items.map((item: { messageId: string }) => item.messageId), ['zz-foreign']);
  } finally {
    await runtime.close();
  }
});

async function mutate(
  runtime: Awaited<ReturnType<typeof fixture>>,
  token: string,
  mutations: object[]
) {
  const response = await runtime.app.inject({
    method: 'POST', url: '/v1/sync/mutations', headers: headers(token),
    payload: { mutations }
  });
  assert.equal(response.statusCode, 200, response.body);
  return response.json().payload.results;
}

test('two devices converge UUID playlists and playlist items', async () => {
  const runtime = await fixture();
  try {
    const tokenA = await login(runtime, 'alice', 'device-a');
    const tokenB = await login(runtime, 'alice', 'device-b');
    await mutate(runtime, tokenA, [{
      mutationId: 'playlist-a-create', entity: 'playlist', operation: 'set',
      entityId: 'playlist-local', baseRevision: 0,
      payload: { title: 'Driving', coverUrl: '', description: '', deleted: false }
    }]);
    await mutate(runtime, tokenB, [{
      mutationId: 'playlist-b-create', entity: 'playlist', operation: 'set',
      entityId: 'playlist-server', baseRevision: 0,
      payload: { title: 'Driving', coverUrl: '', description: '', deleted: false }
    }, {
      mutationId: 'item-add', entity: 'playlistItem', operation: 'set',
      entityId: 'playlist-item-uuid', baseRevision: 0,
      payload: { playlistId: 'playlist-server', mediaId: 'track-1', position: 0, deleted: false }
    }]);
    await mutate(runtime, tokenA, [{
      mutationId: 'item-reorder', entity: 'playlistItem', operation: 'set',
      entityId: 'playlist-item-uuid', baseRevision: 3,
      payload: { playlistId: 'playlist-server', mediaId: 'track-1', position: 7, deleted: false }
    }]);

    const snapshot = await runtime.app.inject({
      method: 'GET', url: '/v1/sync/bootstrap', headers: headers(tokenB)
    });
    const payload = snapshot.json().payload;
    assert.deepEqual(
      payload.playlists.map((item: { playlistId: string }) => item.playlistId).sort(),
      ['playlist-local', 'playlist-server']
    );
    assert.equal(payload.playlistItems[0].itemId, 'playlist-item-uuid');
    assert.equal(payload.playlistItems[0].position, 7);
    await mutate(runtime, tokenB, [{
      mutationId: 'item-remove', entity: 'playlistItem', operation: 'set',
      entityId: 'playlist-item-uuid', baseRevision: 4,
      payload: { playlistId: 'playlist-server', mediaId: 'track-1', position: 7, deleted: true }
    }]);
    const afterRemoval = await runtime.app.inject({
      method: 'GET', url: '/v1/sync/bootstrap', headers: headers(tokenA)
    });
    assert.deepEqual(afterRemoval.json().payload.playlistItems, []);
  } finally {
    await runtime.close();
  }
});

test('v1 inbox derives identity from session and synchronizes user state', async () => {
  const runtime = await fixture();
  try {
    const token = await login(runtime, 'alice', 'device-a');
    const initial = await runtime.app.inject({
      method: 'GET', url: '/v1/inbox?user_id=account-other', headers: headers(token)
    });
    assert.equal(initial.statusCode, 200);
    assert.deepEqual(
      initial.json().payload.items.map((item: { messageId: string }) => item.messageId).sort(),
      ['alice-message', 'broadcast-message']
    );

    const read = await runtime.app.inject({
      method: 'POST', url: '/v1/inbox/alice-message/read', headers: headers(token),
      payload: { mutationId: 'read-alice-message', baseRevision: 0 }
    });
    assert.equal(read.statusCode, 200);
    assert.equal((await runtime.app.qt.store.inbox()).length, 3);
    const me = await runtime.app.inject({
      method: 'GET', url: '/v1/session/me', headers: headers(token)
    });
    assert.equal(me.json().payload.userId, 'account-alice');
    const updated = await runtime.app.inject({
      method: 'GET', url: '/v1/inbox', headers: headers(token)
    });
    const message = updated.json().payload.items.find(
      (item: { messageId: string }) => item.messageId === 'alice-message'
    );
    assert.ok(message, updated.body);
    assert.equal(message.isRead, true);
    assert.ok(message.readAtMs > 0);
  } finally {
    await runtime.close();
  }
});

test('history bootstrap retains only the newest 500 account entries', async () => {
  const data: DatabaseShape = {
    users: [], tokens: [], music: [], favorites: [], inbox: [], uploads: [],
    themes: [], musicThemes: [], tags: [], musicTags: [], tagAliases: [],
    tagProposals: [], playlists: [], playlistSongs: []
  };
  const store = {
    read: async () => data,
    update: async (mutator: (shape: DatabaseShape) => unknown) => mutator(data)
  } as unknown as Store;
  const service = new UserSyncService(new LegacyUserSyncRepository(store));
  await service.mutate('account-alice', Array.from({ length: 501 }, (_, index) => ({
    mutationId: `history-${index}`,
    entity: 'history' as const,
    operation: 'set' as const,
    entityId: `history-${index}`,
    baseRevision: index,
    payload: { mediaId: `track-${index}`, playedAtMs: index, positionMs: 0 }
  })));
  const snapshot = await service.bootstrap('account-alice');
  assert.equal(snapshot.history.length, 500);
  assert.equal(snapshot.history[0].historyId, 'history-500');
  assert.equal(snapshot.history.at(-1)?.historyId, 'history-1');
});
