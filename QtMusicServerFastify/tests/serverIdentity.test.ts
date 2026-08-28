import assert from 'node:assert/strict';
import { mkdtemp, mkdir, readFile, rm, writeFile } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import test from 'node:test';
import {
  loadOrCreateServerIdentity,
  type ServerIdentityConfig
} from '../src/security/serverIdentity.js';

async function fixture(): Promise<{
  root: string;
  config: ServerIdentityConfig;
}> {
  const root = await mkdtemp(join(tmpdir(), 'qtmusic-server-identity-'));
  return {
    root,
    config: {
      serverIdPath: join(root, 'server-id'),
      certificatePath: join(root, 'tls', 'server-cert.pem'),
      privateKeyPath: join(root, 'tls', 'server-key.pem'),
      displayName: 'Test Library'
    }
  };
}

test('server identity is generated once and remains stable', async () => {
  const { root, config } = await fixture();
  try {
    const first = await loadOrCreateServerIdentity(config);
    const second = await loadOrCreateServerIdentity(config);

    assert.equal(second.serverId, first.serverId);
    assert.equal(second.fingerprintSha256, first.fingerprintSha256);
    assert.equal(second.certificatePem, first.certificatePem);
    assert.equal(second.privateKeyPem, first.privateKeyPem);
    assert.equal((await readFile(config.serverIdPath, 'utf8')).trim(), first.serverId);
    assert.match(first.serverId, /^[0-9a-f-]{36}$/i);
    assert.match(first.certificatePem, /BEGIN CERTIFICATE/);
    assert.match(first.privateKeyPem, /BEGIN PRIVATE KEY/);
    assert.match(first.fingerprintSha256, /^(?:[0-9a-f]{2}:){31}[0-9a-f]{2}$/);
  } finally {
    await rm(root, { recursive: true, force: true });
  }
});

test('partial certificate state is rejected instead of rotating identity', async () => {
  const { root, config } = await fixture();
  try {
    await mkdir(join(root, 'tls'), { recursive: true });
    await writeFile(config.certificatePath, 'broken certificate', 'utf8');

    await assert.rejects(
      loadOrCreateServerIdentity(config),
      /certificate and private key must exist together/i
    );
  } finally {
    await rm(root, { recursive: true, force: true });
  }
});
