import assert from 'node:assert/strict';
import { mkdtemp, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import test from 'node:test';
import { buildApp } from '../src/app.js';
import { hashPassword } from '../src/security/passwordHasher.js';
import { pairTestDevice } from './testDevice.js';

async function fixture() {
  const root = await mkdtemp(join(tmpdir(), 'qtmusic-favorite-sync-'));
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
  for (const account of [
    { userId: 'account-alice', username: 'alice' },
    { userId: 'account-bob', username: 'bob' }
  ]) {
    await runtime.accounts.create({
      ...account,
      passwordHash: await hashPassword('secret'),
      displayName: account.username,
      role: 'user'
    });
  }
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

async function accountToken(
  runtime: Awaited<ReturnType<typeof fixture>>,
  username: string,
  deviceId: string
) {
  const deviceAuthorization = await pairTestDevice(runtime.app, runtime.pairing, deviceId);
  const response = await runtime.app.inject({
    method: 'POST',
    url: '/v1/session/login',
    headers: { authorization: deviceAuthorization },
    payload: { username, password: 'secret' }
  });
  assert.equal(response.statusCode, 200);
  return String(response.json().payload.accessToken);
}

function authorization(token: string) {
  return { authorization: `Bearer ${token}` };
}

test('favorite mutations are idempotent and revisions are monotonic', async () => {
  const runtime = await fixture();
  try {
    const token = await accountToken(runtime, 'alice', 'alice-device');
    const firstMutation = {
      mutationId: 'm-1',
      entity: 'favorite',
      operation: 'set',
      entityId: 'track-1',
      baseRevision: 0,
      payload: { liked: true }
    };
    for (let attempt = 0; attempt < 2; attempt++) {
      const response = await runtime.app.inject({
        method: 'POST',
        url: '/v1/sync/mutations',
        headers: authorization(token),
        payload: { mutations: [firstMutation], user_id: 'account-bob' }
      });
      assert.equal(response.statusCode, 200);
      assert.equal(response.json().payload.results[0].revision, 1);
      assert.equal(response.json().payload.results[0].duplicate, attempt === 1);
    }

    const second = await runtime.app.inject({
      method: 'POST',
      url: '/v1/sync/mutations',
      headers: authorization(token),
      payload: {
        mutations: [{
          ...firstMutation,
          mutationId: 'm-2',
          entityId: 'track-2',
          baseRevision: 1
        }]
      }
    });
    assert.equal(second.statusCode, 200);
    assert.equal(second.json().payload.results[0].revision, 2);

    const firstPage = await runtime.app.inject({
      method: 'GET',
      url: '/v1/sync/changes?cursor=0&limit=1',
      headers: authorization(token)
    });
    assert.equal(firstPage.statusCode, 200);
    assert.deepEqual(
      firstPage.json().payload.changes.map((change: { revision: number }) => change.revision),
      [1]
    );
    assert.equal(firstPage.json().payload.hasMore, true);

    const secondPage = await runtime.app.inject({
      method: 'GET',
      url: '/v1/sync/changes?cursor=1&limit=10',
      headers: authorization(token)
    });
    assert.deepEqual(
      secondPage.json().payload.changes.map((change: { revision: number }) => change.revision),
      [2]
    );
    assert.equal(secondPage.json().payload.hasMore, false);

    const removed = await runtime.app.inject({
      method: 'POST',
      url: '/v1/sync/mutations',
      headers: authorization(token),
      payload: {
        mutations: [{
          ...firstMutation,
          mutationId: 'm-3',
          baseRevision: 2,
          payload: { liked: false }
        }]
      }
    });
    assert.equal(removed.json().payload.results[0].revision, 3);
    const removalPage = await runtime.app.inject({
      method: 'GET', url: '/v1/sync/changes?cursor=2', headers: authorization(token)
    });
    assert.equal(removalPage.json().payload.changes[0].payload.liked, false);
    const bootstrap = await runtime.app.inject({
      method: 'GET', url: '/v1/sync/bootstrap', headers: authorization(token)
    });
    assert.deepEqual(
      bootstrap.json().payload.favorites.map((item: { entityId: string }) => item.entityId),
      ['track-2']
    );
  } finally {
    await runtime.close();
  }
});

test('favorite bootstrap and change journal are account isolated', async () => {
  const runtime = await fixture();
  try {
    const alice = await accountToken(runtime, 'alice', 'alice-device');
    const bob = await accountToken(runtime, 'bob', 'bob-device');
    const pairedOnly = await pairTestDevice(runtime.app, runtime.pairing, 'paired-only');
    const denied = await runtime.app.inject({
      method: 'GET', url: '/v1/sync/bootstrap', headers: { authorization: pairedOnly }
    });
    assert.equal(denied.statusCode, 403);
    const mutation = {
      mutationId: 'shared-client-id',
      entity: 'favorite',
      operation: 'set',
      entityId: 'track-private',
      baseRevision: 0,
      payload: { liked: true }
    };
    const applied = await runtime.app.inject({
      method: 'POST', url: '/v1/sync/mutations',
      headers: authorization(alice), payload: { mutations: [mutation] }
    });
    assert.equal(applied.statusCode, 200);

    const aliceBootstrap = await runtime.app.inject({
      method: 'GET', url: '/v1/sync/bootstrap', headers: authorization(alice)
    });
    assert.deepEqual(aliceBootstrap.json().payload.favorites, [{
      entityId: 'track-private', liked: true, revision: 1
    }]);

    const bobChanges = await runtime.app.inject({
      method: 'GET', url: '/v1/sync/changes?cursor=0', headers: authorization(bob)
    });
    assert.equal(bobChanges.statusCode, 200);
    assert.deepEqual(bobChanges.json().payload.changes, []);
    assert.equal(bobChanges.json().payload.toRevision, 0);
  } finally {
    await runtime.close();
  }
});
