import { generateKeyPairSync } from 'node:crypto';
import assert from 'node:assert/strict';
import { mkdir, mkdtemp, rm, writeFile } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { setTimeout as delay } from 'node:timers/promises';
import test from 'node:test';
import { Script } from 'node:vm';
import { proof } from '../deployment/admin-proof.mjs';
import { buildAdminApp } from '../src/admin/adminApp.js';
import { buildApp } from '../src/app.js';

test('dashboard reads live catalog, validates scan body, and stays off the client listener', async () => {
  const directory = await mkdtemp(join(tmpdir(), 'qtmusic-admin-web-'));
  const old = { ...process.env };
  for (const key of Object.keys(process.env)) if (key.startsWith('QTMUSIC_')) delete process.env[key];
  Object.assign(process.env, {
    QTMUSIC_DATA_DIR: directory,
    QTMUSIC_STORAGE_DRIVER: 'json',
    QTMUSIC_TRANSCODING_ENABLED: 'false'
  });
  const music = join(directory, 'music');
  await mkdir(music);
  await writeFile(join(music, '星河 - 晚风.mp3'), 'sample');
  const runtime = await buildApp();
  const { privateKey, publicKey } = generateKeyPairSync('ed25519');
  const { app, csrfToken } = buildAdminApp(runtime, publicKey);
  try {
    const page = await app.inject({ method: 'GET', url: '/', headers: proof(privateKey, 'GET', '/') });
    assert.equal(page.statusCode, 200);
    const nonce = /script-src 'nonce-([^']+)'/.exec(String(page.headers['content-security-policy']))?.[1];
    assert.ok(nonce);
    const scripts = [...page.body.matchAll(/<script([^>]*)>(.*?)<\/script>/gs)];
    assert.ok(scripts.length > 0);
    for (const [, attributes, source] of scripts) {
      assert.equal(attributes.trim(), 'nonce="' + nonce + '"');
      assert.doesNotThrow(() => new Script(source));
    }
    assert.match(page.body, /prefers-reduced-motion/);
    assert.doesNotMatch(page.body, /(?:src|href)="(?:https?:)?\/\//);
    for (const url of ['/', '/api/overview', '/api/devices']) {
      const r = await runtime.app.inject({ method: 'GET', url, remoteAddress: '192.168.0.2' });
      assert.notEqual(r.statusCode, 200);
      assert.doesNotMatch(r.body, /csrf=|晚风/);
    }
    for (const url of ['/v1/admin/status', '/v1/admin/users', '/v1/admin/mvs']) {
      const r = await runtime.app.inject({ method: 'GET', url, remoteAddress: '192.168.0.2' });
      assert.equal(r.statusCode, 403);
    }
    const read = async (url: string) => {
      const res = await app.inject({ method: 'GET', url, headers: proof(privateKey, 'GET', url) });
      assert.equal(res.statusCode, 200);
      assert.equal(res.body.includes(directory), false);
      return res.json().payload;
    };
    assert.equal((await read('/api/overview')).library.total, 1);
    assert.equal((await read('/api/library?q=' + encodeURIComponent('晚风'))).tracks[0].artist, '星河');
    await writeFile(join(music, '星河 - 月光.flac'), 'new');
    const scan = (full: boolean) =>
      app.inject({
        method: 'POST',
        url: '/api/scan',
        headers: { ...proof(privateKey, 'POST', '/api/scan', { full: false }), 'x-qtmusic-csrf': csrfToken },
        payload: { full }
      });
    assert.equal((await scan(true)).statusCode, 403);
    assert.equal((await scan(false)).statusCode, 202);
    for (let i = 0; i < 200 && runtime.catalog.status().running; i++) await delay(10);
    const result = await read('/api/overview');
    assert.equal(result.library.total, 2);
    assert.equal(result.scan.reused, 1);
    assert.equal(result.scan.hashed, 1);
  } finally {
    await app.close();
    await runtime.app.close();
    process.env = old;
    await rm(directory, { recursive: true, force: true });
  }
});
