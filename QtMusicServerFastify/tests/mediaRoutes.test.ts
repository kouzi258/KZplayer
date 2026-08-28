import assert from 'node:assert/strict';
import { mkdtemp, mkdir, rm, writeFile } from 'node:fs/promises';
import { join } from 'node:path';
import { tmpdir } from 'node:os';
import test from 'node:test';
import { buildApp } from '../src/app.js';
import { pairTestDevice } from './testDevice.js';

test('catalog and media routes preserve HEAD and byte-range behavior', async () => {
  const dataDirectory = await mkdtemp(join(tmpdir(), 'qtmusic-media-routes-'));
  const musicDirectory = join(dataDirectory, 'music', 'Nested');
  await mkdir(musicDirectory, { recursive: true });
  const mediaPath = join(musicDirectory, 'Artist - Song.mp3');
  await writeFile(mediaPath, Buffer.from('0123456789'));

  const previous = {
    dataDir: process.env.QTMUSIC_DATA_DIR,
    storage: process.env.QTMUSIC_STORAGE_DRIVER,
    baseUrl: process.env.QTMUSIC_PUBLIC_BASE_URL,
    rescan: process.env.QTMUSIC_CATALOG_RESCAN_SECONDS
  };
  process.env.QTMUSIC_DATA_DIR = dataDirectory;
  process.env.QTMUSIC_STORAGE_DRIVER = 'json';
  process.env.QTMUSIC_PUBLIC_BASE_URL = 'http://127.0.0.1:9001';
  process.env.QTMUSIC_CATALOG_RESCAN_SECONDS = '3600';

  const { app, pairing } = await buildApp();
  try {
    const authorization = await pairTestDevice(app, pairing, 'media-route-tests');
    const authHeaders = { authorization };
    const snapshotResponse = await app.inject({
      method: 'GET',
      url: '/catalog/snapshot',
      headers: authHeaders
    });
    assert.equal(snapshotResponse.statusCode, 200);
    const snapshot = snapshotResponse.json().payload as {
      revision: number;
      total: number;
      list: Array<{ music_id: string; file_size: number; version_tag: string }>;
    };
    assert.equal(snapshot.revision, 1);
    assert.equal(snapshot.total, 1);
    assert.equal(snapshot.list[0].file_size, 10);
    assert.ok(snapshot.list[0].version_tag);
    const musicId = snapshot.list[0].music_id;

    const head = await app.inject({
      method: 'HEAD',
      url: `/media/stream/${musicId}`,
      headers: authHeaders
    });
    assert.equal(head.statusCode, 200);
    assert.equal(head.headers['accept-ranges'], 'bytes');
    assert.equal(head.headers['content-length'], '10');
    assert.ok(head.headers.etag);

    const range = await app.inject({
      method: 'GET',
      url: `/media/stream/${musicId}`,
      headers: { ...authHeaders, range: 'bytes=2-5' }
    });
    assert.equal(range.statusCode, 206);
    assert.equal(range.headers['content-range'], 'bytes 2-5/10');
    assert.equal(range.rawPayload.toString(), '2345');

    const downloadRange = await app.inject({
      method: 'GET',
      url: `/media/download/${musicId}`,
      headers: { ...authHeaders, range: 'bytes=6-' }
    });
    assert.equal(downloadRange.statusCode, 206);
    assert.equal(downloadRange.headers['content-range'], 'bytes 6-9/10');
    assert.equal(downloadRange.rawPayload.toString(), '6789');
    assert.match(String(downloadRange.headers['content-disposition']), /^attachment;/);

    const invalid = await app.inject({
      method: 'GET',
      url: `/media/stream/${musicId}`,
      headers: { ...authHeaders, range: 'bytes=20-' }
    });
    assert.equal(invalid.statusCode, 416);
    assert.equal(invalid.headers['content-range'], 'bytes */10');

    await writeFile(mediaPath, Buffer.from('changed bytes'));
    const changed = await app.inject({
      method: 'HEAD',
      url: `/media/stream/${musicId}`,
      headers: authHeaders
    });
    assert.equal(changed.statusCode, 409);
  } finally {
    await app.close();
    if (previous.dataDir === undefined) delete process.env.QTMUSIC_DATA_DIR;
    else process.env.QTMUSIC_DATA_DIR = previous.dataDir;
    if (previous.storage === undefined) delete process.env.QTMUSIC_STORAGE_DRIVER;
    else process.env.QTMUSIC_STORAGE_DRIVER = previous.storage;
    if (previous.baseUrl === undefined) delete process.env.QTMUSIC_PUBLIC_BASE_URL;
    else process.env.QTMUSIC_PUBLIC_BASE_URL = previous.baseUrl;
    if (previous.rescan === undefined) delete process.env.QTMUSIC_CATALOG_RESCAN_SECONDS;
    else process.env.QTMUSIC_CATALOG_RESCAN_SECONDS = previous.rescan;
    await rm(dataDirectory, { recursive: true, force: true });
  }
});
