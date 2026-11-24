import assert from 'node:assert/strict';
import { mkdtemp, mkdir, writeFile, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import test from 'node:test';
import { buildApp } from '../src/app.js';
import { pairTestDevice } from './testDevice.js';
import { hashPassword } from '../src/security/passwordHasher.js';

test('MV availability advertises only matched files and authenticated streams support seeking', async () => {
  const directory = await mkdtemp(join(tmpdir(), 'qtmusic-mv-'));
  const old = { ...process.env };
  Object.assign(process.env, { QTMUSIC_DATA_DIR: directory, QTMUSIC_STORAGE_DRIVER: 'json', QTMUSIC_TRANSCODING_ENABLED: 'false' });
  await mkdir(join(directory, 'music', 'MV_Video'), { recursive: true });
  await writeFile(join(directory, 'music', 'Singer - Song.mp3'), 'audio');
  await writeFile(join(directory, 'music', 'No Video.mp3'), 'audio2');
  await writeFile(join(directory, 'music', 'MV_Video', 'Singer - Song [MV].mp4'), '0123456789');
  await writeFile(join(directory, 'music', 'MV_Video', 'unmatched.mp4'), 'other');
  const { app, pairing } = await buildApp();
  try {
    const authorization = await pairTestDevice(app, pairing, 'mv-tests');
    const headers = { authorization };
    assert.equal((await app.inject({ method: 'GET', url: '/catalog/mvs' })).statusCode, 401);
    const response = await app.inject({ method: 'GET', url: '/catalog/mvs', headers });
    assert.equal(response.statusCode, 200);
    const catalog = response.json().payload;
    assert.equal(catalog.list.length, 1);
    const mv = catalog.list[0];
    assert.equal(mv.content_type, 'video/mp4');
    assert.equal(JSON.stringify(catalog).includes(directory), false);
    const url = new URL(mv.stream_url).pathname + new URL(mv.stream_url).search;
    assert.equal((await app.inject({ method: 'GET', url })).statusCode, 401);
    const head = await app.inject({ method: 'HEAD', url, headers });
    assert.equal(head.statusCode, 200);
    assert.equal(head.headers['content-length'], '10');
    assert.equal(head.rawPayload.length, 0);
    const range = await app.inject({ method: 'GET', url, headers: { ...headers, range: 'bytes=2-5' } });
    assert.equal(range.statusCode, 206);
    assert.equal(range.rawPayload.toString(), '2345');
    assert.equal(range.headers['content-range'], 'bytes 2-5/10');
    assert.equal(range.headers.etag, head.headers.etag);
    assert.equal((await app.inject({ method: 'GET', url, headers: { ...headers, range: 'bytes=20-' } })).statusCode, 416);
    const audio = (await app.inject({ method: 'GET', url: '/catalog/snapshot', headers })).json().payload.list;
    const absent = audio.find((track: { title: string }) => track.title === 'No Video');
    const unavailable = (await app.inject({ method: 'GET', url: `/media/${absent.music_id}/mv`, headers })).json().payload;
    assert.equal(unavailable.available, false);
    assert.equal(unavailable.mv, null);
    const owner = { userId: 'mv-owner', username: 'mv-owner', displayName: 'MV Owner',
      passwordHash: await hashPassword('owner-password'), role: 'owner' as const };
    await app.qt.accounts.create(owner);
    const login = await app.inject({ method: 'POST', url: '/v1/session/login', headers,
      payload: { username: owner.username, password: 'owner-password' } });
    assert.equal(login.statusCode, 200);
    const adminHeaders = { authorization: `Bearer ${login.json().payload.accessToken}` };
    const admin = await app.inject({ method: 'GET', url: '/v1/admin/mvs', headers: adminHeaders });
    assert.equal(admin.statusCode, 200);
    assert.equal(admin.json().payload.files.length, 2);
    const bindUrl = `/v1/admin/mvs/${absent.music_id}`;
    for (const path of ['../Singer - Song.mp3', '/etc/passwd', 'C:\\private.mp4', 'unmatched.txt', 'missing.mp4']) {
      assert.equal((await app.inject({ method: 'PUT', url: bindUrl, headers: adminHeaders, payload: { relative_path: path } })).statusCode, 400);
    }
    const bound = await app.inject({ method: 'PUT', url: bindUrl, headers: adminHeaders, payload: { relative_path: 'unmatched.mp4' } });
    assert.equal(bound.statusCode, 200);
    assert.equal(bound.json().payload.available, true);
    const disabled = await app.inject({ method: 'PUT', url: `/v1/admin/mvs/${mv.music_id}`, headers: adminHeaders, payload: { relative_path: null } });
    assert.equal(disabled.json().payload.available, false);
    const restored = await app.inject({ method: 'DELETE', url: `/v1/admin/mvs/${mv.music_id}`, headers: adminHeaders });
    assert.equal(restored.json().payload.available, true);
    await writeFile(join(directory, 'music', 'MV_Video', 'Singer - Song [MV].mp4'), 'replacement-longer');
    assert.equal((await app.inject({ method: 'GET', url, headers })).statusCode, 409);
    await rm(join(directory, 'music', 'MV_Video', 'Singer - Song [MV].mp4'));
    assert.equal((await app.inject({ method: 'GET', url, headers })).statusCode, 404);
    assert.equal((await app.inject({ method: 'PUT', url: `/v1/admin/mvs/${mv.music_id}`, headers, payload: { relative_path: 'unmatched.mp4' } })).statusCode, 403);
  } finally {
    await app.close();
    for (const key of Object.keys(process.env)) if (!(key in old)) delete process.env[key];
    Object.assign(process.env, old);
    await rm(directory, { recursive: true, force: true });
  }
});
