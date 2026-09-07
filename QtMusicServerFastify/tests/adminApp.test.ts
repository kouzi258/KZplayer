import assert from 'node:assert/strict';
import { mkdtemp, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import test from 'node:test';
import { buildAdminApp } from '../src/admin/adminApp.js';
import { PairingService } from '../src/security/pairingService.js';
import { SqliteDeviceRepository } from '../src/security/sqlite/sqliteDeviceRepository.js';

test('local admin issues pairing codes and revokes devices without exposing secrets', async () => {
  const root = await mkdtemp(join(tmpdir(), 'qtmusic-admin-'));
  const devices = new SqliteDeviceRepository(join(root, 'devices.db'));
  const pairing = new PairingService(devices, { protocolVersion: 1 });
  const revokedSessions: string[] = [];
  const { app, csrfToken } = buildAdminApp({
    identity: {
      serverId: 'server-test',
      displayName: '<Test & Library>',
      certificatePem: 'certificate-secret',
      privateKeyPem: 'private-key-secret',
      fingerprintSha256: 'aa:bb:cc:dd:ee:ff'
    },
    devices,
    pairing,
    sessions: {
      async revokeDevice(deviceId: string) {
        revokedSessions.push(deviceId);
      }
    }
  });
  try {
    const page = await app.inject({ method: 'GET', url: '/' });
    assert.equal(page.statusCode, 200);
    assert.match(page.body, /&lt;Test &amp; Library&gt;/);
    assert.match(page.body, /aa:bb:cc:dd/);
    assert.doesNotMatch(page.body, /private-key-secret|certificate-secret/);

    const forbidden = await app.inject({ method: 'POST', url: '/api/pairing-code' });
    assert.equal(forbidden.statusCode, 403);

    const issued = await app.inject({
      method: 'POST',
      url: '/api/pairing-code',
      headers: { 'x-qtmusic-csrf': csrfToken }
    });
    assert.equal(issued.statusCode, 200);
    const code = issued.json().payload.code as string;
    const result = await pairing.claim({
      code,
      deviceId: 'admin-test-device',
      displayName: 'Admin Tests',
      protocolVersion: 1,
      remoteAddress: '127.0.0.1'
    });

    const listed = await app.inject({ method: 'GET', url: '/api/devices' });
    assert.equal(listed.statusCode, 200);
    assert.equal(listed.json().payload.devices[0].deviceId, 'admin-test-device');
    assert.doesNotMatch(listed.body, new RegExp(result.token));

    const revoked = await app.inject({
      method: 'POST',
      url: '/api/devices/admin-test-device/revoke',
      headers: { 'x-qtmusic-csrf': csrfToken }
    });
    assert.equal(revoked.statusCode, 200);
    assert.equal(await devices.authenticate(result.token, Date.now()), null);
    assert.deepEqual(revokedSessions, ['admin-test-device']);
  } finally {
    await app.close();
    await devices.close();
    await rm(root, { recursive: true, force: true });
  }
});
