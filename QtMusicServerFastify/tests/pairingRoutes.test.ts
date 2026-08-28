import assert from 'node:assert/strict';
import { mkdtemp, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import test from 'node:test';
import { buildApp } from '../src/app.js';

test('pairing issues a one-use device token and protects catalog routes', async () => {
  const dataDirectory = await mkdtemp(join(tmpdir(), 'qtmusic-pairing-routes-'));
  const previous = new Map<string, string | undefined>();
  for (const [name, value] of Object.entries({
    QTMUSIC_DATA_DIR: dataDirectory,
    QTMUSIC_STORAGE_DRIVER: 'json',
    QTMUSIC_CATALOG_RESCAN_SECONDS: '3600'
  })) {
    previous.set(name, process.env[name]);
    process.env[name] = value;
  }

  const { app, pairing, devices } = await buildApp();
  try {
    const denied = await app.inject({ method: 'GET', url: '/catalog/snapshot' });
    assert.equal(denied.statusCode, 401);

    const info = await app.inject({ method: 'GET', url: '/connection/info' });
    assert.equal(info.statusCode, 200);
    assert.equal(info.json().payload.tlsRequired, true);

    const issued = pairing.issueCode();
    const paired = await app.inject({
      method: 'POST',
      url: '/connection/pair',
      payload: {
        code: issued.code,
        deviceId: 'route-test-device',
        displayName: 'Route Tests',
        protocolVersion: 1
      }
    });
    assert.equal(paired.statusCode, 200);
    const token = paired.json().payload.token as string;
    assert.match(token, /^[A-Za-z0-9_-]{40,}$/);

    const replay = await app.inject({
      method: 'POST',
      url: '/connection/pair',
      payload: {
        code: issued.code,
        deviceId: 'replay-device',
        displayName: 'Replay',
        protocolVersion: 1
      }
    });
    assert.equal(replay.statusCode, 409);

    const allowed = await app.inject({
      method: 'GET',
      url: '/catalog/snapshot',
      headers: { authorization: `Bearer ${token}` }
    });
    assert.equal(allowed.statusCode, 200);

    assert.equal(await devices.revoke('route-test-device', Date.now()), true);
    const revoked = await app.inject({
      method: 'GET',
      url: '/catalog/snapshot',
      headers: { authorization: `Bearer ${token}` }
    });
    assert.equal(revoked.statusCode, 401);
  } finally {
    await app.close();
    for (const [name, value] of previous) {
      if (value === undefined) delete process.env[name];
      else process.env[name] = value;
    }
    await rm(dataDirectory, { recursive: true, force: true });
  }
});

test('pairing rejects incompatible protocol and rate limits repeated failures', async () => {
  const dataDirectory = await mkdtemp(join(tmpdir(), 'qtmusic-pairing-limit-'));
  const oldData = process.env.QTMUSIC_DATA_DIR;
  const oldStorage = process.env.QTMUSIC_STORAGE_DRIVER;
  process.env.QTMUSIC_DATA_DIR = dataDirectory;
  process.env.QTMUSIC_STORAGE_DRIVER = 'json';
  const { app, pairing } = await buildApp();
  try {
    const code = pairing.issueCode().code;
    const mismatch = await app.inject({
      method: 'POST',
      url: '/connection/pair',
      payload: { code, deviceId: 'old-client', displayName: 'Old', protocolVersion: 99 }
    });
    assert.equal(mismatch.statusCode, 426);

    for (let attempt = 0; attempt < 5; ++attempt) {
      const rejected = await app.inject({
        method: 'POST',
        url: '/connection/pair',
        payload: {
          code: '000000',
          deviceId: `bad-${attempt}`,
          displayName: 'Bad',
          protocolVersion: 1
        }
      });
      assert.equal(rejected.statusCode, 409);
    }
    const limited = await app.inject({
      method: 'POST',
      url: '/connection/pair',
      payload: { code: '000000', deviceId: 'limited', displayName: 'Limited', protocolVersion: 1 }
    });
    assert.equal(limited.statusCode, 429);
  } finally {
    await app.close();
    if (oldData === undefined) delete process.env.QTMUSIC_DATA_DIR;
    else process.env.QTMUSIC_DATA_DIR = oldData;
    if (oldStorage === undefined) delete process.env.QTMUSIC_STORAGE_DRIVER;
    else process.env.QTMUSIC_STORAGE_DRIVER = oldStorage;
    await rm(dataDirectory, { recursive: true, force: true });
  }
});
