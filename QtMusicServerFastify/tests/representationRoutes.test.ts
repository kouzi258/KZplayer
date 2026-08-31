import assert from 'node:assert/strict';
import { copyFile, mkdtemp, mkdir, rm, stat, writeFile } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import test from 'node:test';
import { buildApp } from '../src/app.js';
import type { RepresentationProfileDefinition } from '../src/modules/representations/representationProfiles.js';
import type { TranscodeAdapter } from '../src/modules/representations/transcodeAdapter.js';
import { pairTestDevice } from './testDevice.js';

class FakeTranscodeAdapter implements TranscodeAdapter {
  calls = 0;
  async available() { return true; }
  async transcode(sourcePath: string, outputPath: string, _profile: RepresentationProfileDefinition) {
    this.calls += 1;
    await copyFile(sourcePath, outputPath);
  }
  async probe(outputPath: string) {
    return { fileSize: (await stat(outputPath)).size, contentType: 'audio/mp4' };
  }
}

test('prepare publishes one representation and content supports ranges', async () => {
  const directory = await mkdtemp(join(tmpdir(), 'qtmusic-representation-routes-'));
  await mkdir(join(directory, 'music'), { recursive: true });
  await writeFile(join(directory, 'music', 'Artist - Song.mp3'), Buffer.from('0123456789'));
  const previous = new Map<string, string | undefined>();
  for (const [key, value] of Object.entries({
    QTMUSIC_DATA_DIR: directory,
    QTMUSIC_STORAGE_DRIVER: 'json',
    QTMUSIC_PUBLIC_BASE_URL: 'http://127.0.0.1:9001',
    QTMUSIC_TRANSCODING_ENABLED: 'true',
    QTMUSIC_REPRESENTATIONS_MAX_BYTES: '1048576',
    QTMUSIC_REPRESENTATIONS_MIN_FREE_BYTES: '0'
  })) { previous.set(key, process.env[key]); process.env[key] = value; }
  const adapter = new FakeTranscodeAdapter();
  const { app, pairing } = await buildApp({ transcodeAdapter: adapter });
  try {
    const authorization = await pairTestDevice(app, pairing, 'representation-route-tests');
    const headers = { authorization };
    const snapshot = await app.inject({ method: 'GET', url: '/catalog/snapshot', headers });
    const mediaId = snapshot.json().payload.list[0].music_id as string;
    const first = await app.inject({
      method: 'POST', url: `/media/representations/${mediaId}/high/prepare`, headers
    });
    assert.equal(first.statusCode, 202);
    assert.equal(first.json().payload.actual_profile, 'mp3');
    assert.match(first.json().payload.fallback.stream_url, /\/media\/stream\//);

    let ready = false;
    for (let attempt = 0; attempt < 50 && !ready; attempt += 1) {
      await new Promise((resolve) => setTimeout(resolve, 10));
      const response = await app.inject({
        method: 'GET', url: `/media/representations/${mediaId}/high`, headers
      });
      ready = response.statusCode === 200;
    }
    assert.equal(ready, true);
    assert.equal(adapter.calls, 1);
    const range = await app.inject({
      method: 'GET', url: `/media/representations/${mediaId}/high/content`,
      headers: { ...headers, range: 'bytes=2-5' }
    });
    assert.equal(range.statusCode, 206);
    assert.equal(range.headers['content-type'], 'audio/mp4');
    assert.equal(range.rawPayload.toString(), '2345');
  } finally {
    await app.close();
    for (const [key, value] of previous) {
      if (value === undefined) delete process.env[key]; else process.env[key] = value;
    }
    await rm(directory, { recursive: true, force: true });
  }
});
