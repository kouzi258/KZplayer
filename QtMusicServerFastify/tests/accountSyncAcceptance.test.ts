import assert from 'node:assert/strict';
import { mkdtemp, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import test from 'node:test';
import { request as httpsRequest } from 'node:https';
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

test('administrator creates an ordinary account that can log in', async () => {
  const runtime = await fixture();
  try {
    const owner = await login(runtime, 'owner', 'owner-secret', 'device-owner-create');
    const created = await runtime.app.inject({
      method: 'POST', url: '/v1/admin/users',
      headers: { authorization: owner },
      payload: {
        username: 'new-user',
        password: 'new-user-secret',
        displayName: 'New User'
      }
    });
    assert.equal(created.statusCode, 201, created.body);
    assert.equal(created.json().payload.user.roles[0], 'user');

    const duplicate = await runtime.app.inject({
      method: 'POST', url: '/v1/admin/users',
      headers: { authorization: owner },
      payload: { username: 'new-user', password: 'another-secret' }
    });
    assert.equal(duplicate.statusCode, 409, duplicate.body);

    const token = await login(runtime, 'new-user', 'new-user-secret', 'device-new-user');
    assert.match(token, /^Bearer /);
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
    const ready = await runtime.app.inject({ method: 'GET', url: '/health/ready' });
    assert.equal(ready.statusCode, 200);
    assert.deepEqual(ready.json().payload, health.json().payload);
  } finally {
    await runtime.close();
  }
});

test('paired device registers an ordinary account and receives a device-bound session', async () => {
  const runtime = await fixture();
  try {
    const headers = { authorization: await pairTestDevice(runtime.app, runtime.pairing, 'device-register') };
    const response = await runtime.app.inject({
      method: 'POST', url: '/v1/session/register', headers,
      payload: { username: ' listener ', displayName: 'Listener', password: 'listener-secret' }
    });
    assert.equal(response.statusCode, 201, response.body);
    const session = response.json().payload;
    assert.deepEqual(session.roles, ['user']);
    assert.equal(session.username, 'listener');
    assert.equal(session.deviceId, 'device-register');
    assert.ok(session.accessToken.startsWith('ats_'));
    assert.equal(session.passwordHash, undefined);
    const me = await runtime.app.inject({
      method: 'GET', url: '/v1/session/me',
      headers: { authorization: `Bearer ${session.accessToken}` }
    });
    assert.equal(me.statusCode, 200, me.body);
    assert.equal(me.json().payload.userId, session.userId);
    const duplicate = await runtime.app.inject({
      method: 'POST', url: '/v1/session/register', headers,
      payload: { username: 'LISTENER', password: 'listener-secret' }
    });
    assert.equal(duplicate.statusCode, 409, duplicate.body);
    assert.notEqual((await runtime.accounts.findByUsername('listener'))?.passwordHash, 'listener-secret');
  } finally { await runtime.close(); }
});

test('registration requires an active paired device and cannot grant administrator roles', async () => {
  const runtime = await fixture();
  try {
    const payload = { username: 'registered-user', password: 'registered-secret' };
    const anonymous = await runtime.app.inject({ method: 'POST', url: '/v1/session/register', payload });
    assert.equal(anonymous.statusCode, 401, anonymous.body);
    const owner = await login(runtime, 'owner', 'owner-secret', 'owner-not-device');
    const account = await runtime.app.inject({
      method: 'POST', url: '/v1/session/register', headers: { authorization: owner }, payload
    });
    assert.equal(account.statusCode, 403, account.body);
    const headers = { authorization: await pairTestDevice(runtime.app, runtime.pairing, 'register-permissions') };
    const invalid = await runtime.app.inject({
      method: 'POST', url: '/v1/session/register', headers,
      payload: { username: '   ', password: 'registered-secret' }
    });
    assert.equal(invalid.statusCode, 400, invalid.body);
    const elevated = await runtime.app.inject({
      method: 'POST', url: '/v1/session/register', headers, payload: { ...payload, role: 'owner', roles: ['admin'] }
    });
    assert.equal(elevated.statusCode, 201, elevated.body);
    assert.deepEqual(elevated.json().payload.roles, ['user']);
    const denied = await runtime.app.inject({
      method: 'POST', url: '/v1/admin/users',
      headers: { authorization: `Bearer ${elevated.json().payload.accessToken}` },
      payload: { username: 'forbidden-user', password: 'forbidden-secret' }
    });
    assert.equal(denied.statusCode, 403, denied.body);
    await runtime.devices.revoke('register-permissions', Date.now());
    const revoked = await runtime.app.inject({
      method: 'POST', url: '/v1/session/register', headers,
      payload: { ...payload, username: 'revoked-user' }
    });
    assert.equal(revoked.statusCode, 401, revoked.body);
  } finally { await runtime.close(); }
});

test('concurrent registrations converge to one account and a conflict response', async () => {
  const runtime = await fixture();
  try {
    const headers = { authorization: await pairTestDevice(runtime.app, runtime.pairing, 'register-race') };
    const responses = await Promise.all([1, 2].map(() => runtime.app.inject({
      method: 'POST', url: '/v1/session/register', headers,
      payload: { username: 'one-user', password: 'registered-secret' }
    })));
    assert.deepEqual(responses.map((response) => response.statusCode).sort(), [201, 409]);
    assert.equal((await runtime.accounts.list()).filter((account) => account.username === 'one-user').length, 1);
  } finally { await runtime.close(); }
});

test('real HTTPS binding advertises registration and signs a new ordinary user in', async () => {
  const runtime = await fixture();
  try {
    const address = await runtime.app.listen({ host: '127.0.0.1', port: 0 });
    async function call(method: string, path: string, payload?: unknown, authorization?: string) {
      const data = payload === undefined ? undefined : JSON.stringify(payload);
      return new Promise<{ status: number; body: Record<string, any> }>((resolve, reject) => {
        const request = httpsRequest(new URL(path, address), {
          method,
          ca: runtime.identity.certificatePem,
          // Trust the freshly created server certificate and verify its generated DNS name.
          servername: 'qtmusic.local',
          headers: {
            ...(authorization ? { authorization } : {}),
            ...(data ? { 'content-type': 'application/json', 'content-length': Buffer.byteLength(data) } : {})
          }
        }, (response) => {
          const chunks: Buffer[] = [];
          response.on('data', (chunk: Buffer) => chunks.push(chunk));
          response.on('end', () => {
            try { resolve({ status: response.statusCode!, body: JSON.parse(Buffer.concat(chunks).toString()) }); }
            catch (error) { reject(error); }
          });
          response.on('error', reject);
        });
        request.setTimeout(5000, () => request.destroy(new Error('HTTPS registration timed out')));
        request.on('error', reject);
        request.end(data);
      });
    }
    const info = await call('GET', '/connection/info');
    assert.equal(info.status, 200);
    assert.equal(info.body.payload.accountRegistration.endpoint, '/v1/session/register');
    assert.equal(info.body.payload.accountRegistration.requiresPairedDevice, true);
    const { code } = runtime.pairing.issueCode();
    const paired = await call('POST', '/connection/pair', {
      code, deviceId: 'https-registration-device', displayName: 'HTTPS client', protocolVersion: 1
    });
    assert.equal(paired.status, 200);
    const deviceAuth = `Bearer ${paired.body.payload.token}`;
    const registered = await call('POST', '/v1/session/register', {
      username: 'https-listener', displayName: 'HTTPS Listener', password: 'https-listener-secret'
    }, deviceAuth);
    assert.equal(registered.status, 201);
    assert.deepEqual(registered.body.payload.roles, ['user']);
    const userAuth = `Bearer ${registered.body.payload.accessToken}`;
    const me = await call('GET', '/v1/session/me', undefined, userAuth);
    assert.equal(me.status, 200);
    assert.equal(me.body.payload.userId, registered.body.payload.userId);
    const loggedIn = await call('POST', '/v1/session/login', {
      username: 'https-listener', password: 'https-listener-secret'
    }, deviceAuth);
    assert.equal(loggedIn.status, 200);
    assert.equal(loggedIn.body.payload.userId, registered.body.payload.userId);
  } finally { await runtime.close(); }
});
