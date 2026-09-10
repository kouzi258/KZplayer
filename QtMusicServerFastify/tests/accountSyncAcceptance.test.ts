import assert from 'node:assert/strict';
import { mkdtemp, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import test from 'node:test';
import { buildApp } from '../src/app.js';
import { hashPassword } from '../src/security/passwordHasher.js';
import { pairTestDevice } from './testDevice.js';

async function fixture() {
  const root = await mkdtemp(join(tmpdir(), 'qtmusic-account-acceptance-'));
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
  await runtime.accounts.create({
    userId: 'account-owner', username: 'owner',
    passwordHash: await hashPassword('owner-secret'),
    displayName: 'Owner', role: 'owner'
  });
  await runtime.accounts.create({
    userId: 'account-alice', username: 'alice',
    passwordHash: await hashPassword('alice-secret'),
    displayName: 'Alice', role: 'user'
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
  password: string,
  deviceId: string
) {
  const deviceAuthorization = await pairTestDevice(runtime.app, runtime.pairing, deviceId);
  const response = await runtime.app.inject({
    method: 'POST', url: '/v1/session/login',
    headers: { authorization: deviceAuthorization },
    payload: { username, password }
  });
  assert.equal(response.statusCode, 200, response.body);
  return `Bearer ${String(response.json().payload.accessToken)}`;
}

test('two paired devices converge queued user data and inbox state', async () => {
  const runtime = await fixture();
  try {
    const first = await login(runtime, 'alice', 'alice-secret', 'device-a');
    const second = await login(runtime, 'alice', 'alice-secret', 'device-b');
    const owner = await login(runtime, 'owner', 'owner-secret', 'device-owner');

    const deniedMessage = await runtime.app.inject({
      method: 'POST', url: '/v1/admin/inbox', headers: { authorization: first },
      payload: { userId: 'account-alice', subject: 'Denied', body: 'Denied' }
    });
    assert.equal(deniedMessage.statusCode, 403);

    // These mutations model the durable batch accumulated by device A while offline.
    const queuedMutations = [{
      mutationId: 'offline-favorite', entity: 'favorite', operation: 'set',
      entityId: 'track-1', baseRevision: 0, payload: { liked: true }
    }, {
      mutationId: 'offline-playlist', entity: 'playlist', operation: 'set',
      entityId: 'playlist-1', baseRevision: 0,
      payload: { title: 'Offline mix', coverUrl: '', description: '', deleted: false }
    }, {
      mutationId: 'offline-playlist-item', entity: 'playlistItem', operation: 'set',
      entityId: 'item-1', baseRevision: 0,
      payload: { playlistId: 'playlist-1', mediaId: 'track-1', position: 0, deleted: false }
    }, {
      mutationId: 'offline-history', entity: 'history', operation: 'set',
      entityId: 'history-1', baseRevision: 0,
      payload: { mediaId: 'track-1', playedAtMs: 1000, positionMs: 42000 }
    }];
    const uploaded = await runtime.app.inject({
      method: 'POST', url: '/v1/sync/mutations',
      headers: { authorization: first }, payload: { mutations: queuedMutations }
    });
    assert.equal(uploaded.statusCode, 200, uploaded.body);
    assert.equal(uploaded.json().payload.results.length, queuedMutations.length);

    const sent = await runtime.app.inject({
      method: 'POST', url: '/v1/admin/inbox', headers: { authorization: owner },
      payload: { userId: 'account-alice', subject: 'Welcome', body: 'Connected', category: 'notice' }
    });
    assert.equal(sent.statusCode, 200, sent.body);

    const snapshot = await runtime.app.inject({
      method: 'GET', url: '/v1/sync/bootstrap', headers: { authorization: second }
    });
    assert.equal(snapshot.statusCode, 200, snapshot.body);
    const projection = snapshot.json().payload;
    assert.deepEqual(projection.favorites, [{ entityId: 'track-1', liked: true, revision: 1 }]);
    assert.equal(projection.playlists[0].playlistId, 'playlist-1');
    assert.equal(projection.playlistItems[0].itemId, 'item-1');
    assert.equal(projection.history[0].positionMs, 42000);

    const inbox = await runtime.app.inject({
      method: 'GET', url: '/v1/inbox', headers: { authorization: second }
    });
    const message = inbox.json().payload.items.find(
      (item: { subject: string }) => item.subject === 'Welcome'
    );
    assert.ok(message, inbox.body);
    const read = await runtime.app.inject({
      method: 'POST', url: `/v1/inbox/${message.messageId}/read`,
      headers: { authorization: second },
      payload: { mutationId: 'read-welcome', baseRevision: projection.revision }
    });
    assert.equal(read.statusCode, 200, read.body);

    const firstInbox = await runtime.app.inject({
      method: 'GET', url: '/v1/inbox', headers: { authorization: first }
    });
    const converged = firstInbox.json().payload.items.find(
      (item: { messageId: string }) => item.messageId === message.messageId
    );
    assert.equal(converged.isRead, true);
  } finally {
    await runtime.close();
  }
});

test('health separates liveness from dependency readiness', async () => {
  const runtime = await fixture();
  try {
    const live = await runtime.app.inject({ method: 'GET', url: '/health/live' });
    assert.equal(live.statusCode, 200);
    assert.equal(live.json().payload.status, 'alive');
    const health = await runtime.app.inject({ method: 'GET', url: '/health' });
    assert.equal(health.statusCode, 200);
    assert.deepEqual(health.json().payload, {
      status: 'ready', alive: true, ready: true, degraded: false,
      dependencies: { storage: 'ready', catalog: 'ready' }
    });
  } finally {
    await runtime.close();
  }
});
