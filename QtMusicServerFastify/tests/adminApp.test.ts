import { generateKeyPairSync } from 'node:crypto';
import { proof } from '../deployment/admin-proof.mjs';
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
  const { privateKey, publicKey } = generateKeyPairSync('ed25519');
  const { app, csrfToken } = buildAdminApp(
    {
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
    },
    publicKey
  );
  try {
    const denied = async (headers = {}, remoteAddress = '127.0.0.1') => {
      const res = await app.inject({ method: 'GET', url: '/', remoteAddress, headers });
      assert.equal(res.statusCode, 403);
      assert.doesNotMatch(res.body, /Library|csrf=/);
    };
    await denied();
    await denied(proof(generateKeyPairSync('ed25519').privateKey, 'GET', '/'));
    await denied(proof(privateKey, 'GET', '/'), '192.168.1.6');
    await denied({ ...proof(privateKey, 'GET', '/'), host: 'outside.invalid' });
    await denied({ ...proof(privateKey, 'GET', '/'), origin: 'https://outside.invalid' });
    await denied({ ...proof(privateKey, 'GET', '/'), 'x-forwarded-for': '127.0.0.1' });
    const ticket = proof(privateKey, 'GET', '/');
    const page = await app.inject({ method: 'GET', url: '/', headers: ticket });
    await denied(ticket);
    assert.match(page.headers['content-security-policy'] as string, /frame-ancestors 'none'/);
    assert.equal(page.statusCode, 200);
    assert.match(page.body, /&lt;Test &amp; Library&gt;/);
    assert.match(page.body, /aa:bb:cc:dd/);
    assert.doesNotMatch(page.body, /private-key-secret|certificate-secret/);

    const forbidden = await app.inject({
      method: 'POST',
      url: '/api/pairing-code',
      headers: proof(privateKey, 'POST', '/api/pairing-code')
    });
    assert.equal(forbidden.statusCode, 403);

    const issued = await app.inject({
      method: 'POST',
      url: '/api/pairing-code',
      headers: { ...proof(privateKey, 'POST', '/api/pairing-code'), 'x-qtmusic-csrf': csrfToken }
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

    const listed = await app.inject({
      method: 'GET',
      url: '/api/devices',
      headers: proof(privateKey, 'GET', '/api/devices')
    });
    assert.equal(listed.statusCode, 200);
    assert.equal(listed.json().payload.devices[0].deviceId, 'admin-test-device');
    assert.doesNotMatch(listed.body, new RegExp(result.token));

    const revoked = await app.inject({
      method: 'POST',
      url: '/api/devices/admin-test-device/revoke',
      headers: {
        ...proof(privateKey, 'POST', '/api/devices/admin-test-device/revoke'),
        'x-qtmusic-csrf': csrfToken
      }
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
