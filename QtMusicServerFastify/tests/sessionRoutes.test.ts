import assert from 'node:assert/strict';
import { mkdtemp, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import test from 'node:test';
import { buildApp } from '../src/app.js';
import { hashPassword } from '../src/security/passwordHasher.js';
import { pairTestDevice } from './testDevice.js';

async function sessionFixture() {
  const root = await mkdtemp(join(tmpdir(), 'qtmusic-sessions-'));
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
    userId: 'account-alice',
    username: 'alice',
    passwordHash: await hashPassword('secret'),
    displayName: 'Alice',
    role: 'user'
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
  app: Awaited<ReturnType<typeof buildApp>>['app'],
  deviceAuthorization: string
) {
  const response = await app.inject({
    method: 'POST',
    url: '/v1/session/login',
    headers: { authorization: deviceAuthorization },
    payload: { username: 'alice', password: 'secret' }
  });
  assert.equal(response.statusCode, 200);
  return response.json().payload as {
    accessToken: string;
    refreshToken: string;
    accessExpiresAtMs: number;
    refreshExpiresAtMs: number;
  };
}

test('paired device receives a rotating account session', async () => {
  const fixture = await sessionFixture();
  try {
    const device = await pairTestDevice(fixture.app, fixture.pairing, 'device-a');
    const first = await login(fixture.app, device);
    assert.match(first.accessToken, /^ats_/);
    assert.match(first.refreshToken, /^rts_/);
    assert.ok(first.accessExpiresAtMs < first.refreshExpiresAtMs);

    const me = await fixture.app.inject({
      method: 'GET',
      url: '/v1/session/me',
      headers: { authorization: `Bearer ${first.accessToken}` }
    });
    assert.equal(me.statusCode, 200);
    assert.equal(me.json().payload.userId, 'account-alice');

    const refreshed = await fixture.app.inject({
      method: 'POST',
      url: '/v1/session/refresh',
      headers: { authorization: `Bearer ${first.refreshToken}` }
    });
    assert.equal(refreshed.statusCode, 200);
    const second = refreshed.json().payload;
    assert.notEqual(second.accessToken, first.accessToken);
    assert.notEqual(second.refreshToken, first.refreshToken);

    const replay = await fixture.app.inject({
      method: 'POST',
      url: '/v1/session/refresh',
      headers: { authorization: `Bearer ${first.refreshToken}` }
    });
    assert.equal(replay.statusCode, 401);

    const revokedFamily = await fixture.app.inject({
      method: 'GET',
      url: '/v1/session/me',
      headers: { authorization: `Bearer ${second.accessToken}` }
    });
    assert.equal(revokedFamily.statusCode, 401);

    const third = await login(fixture.app, device);
    const logout = await fixture.app.inject({
      method: 'POST',
      url: '/v1/session/logout',
      headers: { authorization: `Bearer ${third.accessToken}` }
    });
    assert.equal(logout.statusCode, 200);
    const loggedOut = await fixture.app.inject({
      method: 'GET',
      url: '/v1/session/me',
      headers: { authorization: `Bearer ${third.accessToken}` }
    });
    assert.equal(loggedOut.statusCode, 401);
  } finally {
    await fixture.close();
  }
});

test('device revocation invalidates only sessions bound to that device', async () => {
  const fixture = await sessionFixture();
  try {
    const deviceA = await pairTestDevice(fixture.app, fixture.pairing, 'device-a');
    const deviceB = await pairTestDevice(fixture.app, fixture.pairing, 'device-b');
    const sessionA = await login(fixture.app, deviceA);
    const sessionB = await login(fixture.app, deviceB);

    assert.equal(await fixture.devices.revoke('device-a', Date.now()), true);
    await fixture.sessions.revokeDevice('device-a');

    const denied = await fixture.app.inject({
      method: 'GET', url: '/v1/session/me',
      headers: { authorization: `Bearer ${sessionA.accessToken}` }
    });
    const allowed = await fixture.app.inject({
      method: 'GET', url: '/v1/session/me',
      headers: { authorization: `Bearer ${sessionB.accessToken}` }
    });
    assert.equal(denied.statusCode, 401);
    assert.equal(allowed.statusCode, 200);
  } finally {
    await fixture.close();
  }
});
