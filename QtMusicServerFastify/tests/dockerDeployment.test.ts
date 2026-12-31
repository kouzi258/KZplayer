import { generateKeyPairSync } from 'node:crypto';
import assert from 'node:assert/strict';
import { mkdtemp, readFile, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import test from 'node:test';
import https from 'node:https';
import { once } from 'node:events';
import { buildAdminApp } from '../src/admin/adminApp.js';
import { PairingService } from '../src/security/pairingService.js';
import { SqliteDeviceRepository } from '../src/security/sqlite/sqliteDeviceRepository.js';
import { loadOrCreateServerIdentity } from '../src/security/serverIdentity.js';
import { MySqlStore } from '../src/storage/mysql/mysqlStore.js';
import { columnMigrations, schemaStatements } from '../src/storage/mysql/schema.js';
// Deployment utilities are plain Node modules so they need no TypeScript runtime in the image.
import { adminRequest } from '../deployment/admin.mjs';
import { probe } from '../deployment/healthcheck.mjs';

test('container administration uses existing loopback pairing and revocation routes', async () => {
  const root = await mkdtemp(join(tmpdir(), 'qtmusic-docker-admin-'));
  const devices = new SqliteDeviceRepository(join(root, 'devices.db'));
  const pairing = new PairingService(devices, { protocolVersion: 1 });
  let bootstrapCode: string | null = '12345678';
  const { publicKey,privateKey }=generateKeyPairSync("ed25519");
  const { app } = buildAdminApp({ devices, pairing, bootstrap: {
    takePreparedCode: () => {
      const code = bootstrapCode;
      bootstrapCode = null;
      return code;
    }
  }, identity: {
    serverId: 'test', displayName: 'Docker test', certificatePem: '', privateKeyPem: '',
    fingerprintSha256: 'aa:bb'
  } },publicKey);
  try {
    const address = await app.listen({ host: '127.0.0.1', port: 0 });
    const port = Number(new URL(address).port);
    assert.deepEqual(await adminRequest('bootstrap-code', undefined, port, privateKey), { code: '12345678' });
    await assert.rejects(adminRequest('bootstrap-code', undefined, port, privateKey), /HTTP 404/);
    const result = await adminRequest('pairing-code', undefined, port, privateKey);
    assert.match(result.code, /^\d{6}$/);
    const paired = await pairing.claim({ code: result.code, deviceId: 'container-test',
      displayName: 'Desktop', protocolVersion: 1, remoteAddress: '127.0.0.1' });
    const listed = await adminRequest('devices', undefined, port, privateKey);
    assert.equal(listed.devices[0].deviceId, 'container-test');
    assert.equal(JSON.stringify(listed).includes(paired.token), false);
    assert.equal((await adminRequest('revoke', 'container-test', port, privateKey)).revoked, true);
    assert.equal(await devices.authenticate(paired.token, Date.now()), null);
    await assert.rejects(adminRequest('revoke', undefined, port, privateKey), /device ID/);
    await assert.rejects(adminRequest('unknown', undefined, port, privateKey), /Use bootstrap-code/);
  } finally {
    await app.close();
    await devices.close();
    await rm(root, { recursive: true, force: true });
  }
});

test('container probe requires ready health and rejects degraded dependencies', async () => {
  const root = await mkdtemp(join(tmpdir(), 'qtmusic-docker-health-'));
  const identity = await loadOrCreateServerIdentity({ serverIdPath: join(root, 'id'),
    certificatePath: join(root, 'cert.pem'), privateKeyPath: join(root, 'key.pem'), displayName: 'Test' });
  let status = 200;
  let body = JSON.stringify({ code: 0, payload: { status: 'ready' } });
  const server = https.createServer({ cert: identity.certificatePem, key: identity.privateKeyPem }, (req, res) => {
    assert.equal(req.url, '/health');
    res.writeHead(status).end(body);
  });
  try {
    server.listen(0, '127.0.0.1');
    await once(server, 'listening');
    const address = server.address();
    assert.ok(address && typeof address !== 'string');
    const ready = await probe(address.port) as { status: string };
    assert.equal(ready.status, 'ready');
    body = JSON.stringify({ code: 0, payload: { status: 'degraded' } });
    await assert.rejects(probe(address.port));
    status = 503;
    await assert.rejects(probe(address.port));
    status = 200;
    body = 'not json';
    await assert.rejects(probe(address.port));
    body = '{}';
    await assert.rejects(probe(address.port));
    await new Promise<void>((resolve) => server.close(() => resolve()));
    await assert.rejects(probe(address.port));
  } finally {
    server.closeAllConnections();
    if (server.listening) await new Promise<void>((resolve) => server.close(() => resolve()));
    await rm(root, { recursive: true, force: true });
  }
});

test('deployment keeps data and administration out of the build and published ports', async () => {
  const source = async (path: string) => readFile(new URL('../' + path, import.meta.url), 'utf8');
  const compose = await source('deployment/compose.yaml');
  assert.equal((compose.match(/^    ports:/gm) ?? []).length, 1);
  assert.match(compose, /condition: service_healthy/);
  assert.match(compose, /mysql-data:\/var\/lib\/mysql/);
  assert.match(compose, /server-data:\/app\/data/);
  assert.match(compose, /read_only: false/);
  assert.match(compose, /QTMUSIC_UPLOAD_MAX_BYTES/);
  assert.match(compose, /QTMUSIC_MDNS_ENABLED: "false"/);
  const dockerfile = await source('Dockerfile');
  assert.match(dockerfile, /--frozen-lockfile/);
  assert.match(dockerfile, /USER node/);
  assert.doesNotMatch(dockerfile, /COPY \. /);
  const ignore = await source('.dockerignore');
  assert.ok(ignore.startsWith('**\n'));
  assert.doesNotMatch(ignore, /!.*(?:\.env|data\/|music\/|node_modules)/);
  const appSource = await source('src/app.ts');
  assert.doesNotMatch(appSource, /app\.log\.[^(]+\([^\n]*bootstrapCode/);
  const interruption = await source('deployment/mysql-interruption.mjs');
  assert.match(interruption, /pause', 'mysql/);
  assert.match(interruption, /unpause', 'mysql/);
  assert.match(interruption, /Container logs contain a database secret/);
  const bootstrapCli = await source('deployment/admin-cli.mjs');
  assert.match(bootstrapCli, /server-cert\.pem/);
  assert.match(bootstrapCli, /ca,/);
  assert.doesNotMatch(bootstrapCli, /NODE_TLS_REJECT_UNAUTHORIZED|rejectUnauthorized:\s*false/);
  for (const launcher of ['deployment/start.sh', 'deployment/start.ps1']) {
    const script = await source(launcher);
    assert.match(script, /--wait --wait-timeout 300/);
    assert.doesNotMatch(script, /down\s+-v|volume\s+rm|prune/);
  }
});

test('MySQL schema migrations use syntax supported by MySQL 8.4', () => {
  assert.doesNotMatch(schemaStatements.join('\n'), /ALTER\s+TABLE[\s\S]*ADD\s+COLUMN\s+IF\s+NOT\s+EXISTS/i);
  assert.deepEqual(columnMigrations
    .filter(({ table }) => table === 'uploads')
    .map(({ table, column }) => `${table}.${column}`), [
    'uploads.updated_at',
    'uploads.reviewer_user_id',
    'uploads.review_detail',
    'uploads.published_media_id',
    'uploads.current_operation_id'
  ]);
});

test('MySQL shutdown drains queued writes before ending its pool and can be repeated', async () => {
  const store = new MySqlStore({ host: 'unused', port: 3306, user: 'unused', password: '',
    database: 'unused', connectionLimit: 1, repairDanglingLinks: false });
  let drain = () => {};
  let ended = 0;
  const pending = new Promise<void>((resolve) => { drain = resolve; });
  Object.defineProperty(store, 'writeQueue', { value: pending, writable: true });
  Object.defineProperty(store, 'pool', { value: { end: async () => { ended++; } }, writable: true });
  const closing = store.close();
  await Promise.resolve();
  assert.equal(ended, 0);
  drain();
  await closing;
  assert.equal(ended, 1);
  await store.close();
  assert.equal(ended, 1);
});
