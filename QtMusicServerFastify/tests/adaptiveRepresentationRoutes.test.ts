import assert from 'node:assert/strict';
import { copyFile, mkdtemp, mkdir, rm, stat, writeFile } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { spawnSync } from 'node:child_process';
import test from 'node:test';
import { buildApp } from '../src/app.js';
import { ExternalFfmpegAdapter } from '../src/modules/representations/externalFfmpegAdapter.js';
import type { RepresentationProfileDefinition } from '../src/modules/representations/representationProfiles.js';
import type { TranscodeAdapter } from '../src/modules/representations/transcodeAdapter.js';
import { pairTestDevice } from './testDevice.js';

class Adapter implements TranscodeAdapter {
  calls: string[] = [];
  constructor(private readonly ready = true) {}
  async available() { return this.ready; }
  async transcode(source: string, output: string, profile: RepresentationProfileDefinition) {
    this.calls.push(profile.id);
    await new Promise((resolve) => setTimeout(resolve, 20));
    await copyFile(source, output);
  }
  async probe(output: string) { return { fileSize: (await stat(output)).size, contentType: 'audio/mp4' }; }
}

async function fixture(adapter: TranscodeAdapter, run: (app: Awaited<ReturnType<typeof buildApp>>['app'], id: string, authorization: string, directory: string) => Promise<void>, real = false) {
  const directory = await mkdtemp(join(tmpdir(), 'qtmusic-adaptive-'));
  const music = join(directory, 'music');
  await mkdir(music);
  const previous = { ...process.env };
  Object.assign(process.env, {
    QTMUSIC_DATA_DIR: directory, QTMUSIC_STORAGE_DRIVER: 'json',
    QTMUSIC_PUBLIC_BASE_URL: 'http://127.0.0.1:9001', QTMUSIC_TRANSCODING_ENABLED: 'true',
    QTMUSIC_REPRESENTATIONS_MIN_FREE_BYTES: '0', QTMUSIC_LOG_LEVEL: 'silent'
  });
  let app: Awaited<ReturnType<typeof buildApp>>['app'] | undefined;
  try {
    if (real) {
      const source = spawnSync(process.env.QTMUSIC_TEST_FFMPEG!, ['-hide_banner', '-loglevel', 'error', '-f', 'lavfi',
        '-i', 'anoisesrc=color=pink:duration=30:sample_rate=48000', '-ac', '2', '-c:a', 'pcm_s16le', join(music, 'Test.wav')]);
      assert.equal(source.status, 0, source.stderr.toString());
    } else await writeFile(join(music, 'Artist - Song.mp3'), '0123456789');
    const built = await buildApp({ transcodeAdapter: adapter });
    app = built.app;
    const authorization = await pairTestDevice(app, built.pairing, 'adaptive-tests');
    const snapshot = await app.inject({ method: 'GET', url: '/catalog/snapshot', headers: { authorization } });
    const id = snapshot.json().payload.list[0].music_id as string;
    await run(app, id, authorization, directory);
  } finally {
    await app?.close();
    for (const key of Object.keys(process.env)) if (!(key in previous)) delete process.env[key];
    Object.assign(process.env, previous);
    await rm(directory, { recursive: true, force: true });
  }
}

async function ready(app: Awaited<ReturnType<typeof buildApp>>['app'], id: string, authorization: string, network: object = {}) {
  for (let attempt = 0; attempt < 250; attempt++) {
    const response = await app.inject({ method: 'POST', url: `/media/representations/${id}/auto/prepare`,
      headers: { authorization }, payload: { network } });
    if (response.statusCode !== 202) return response;
    assert.equal(response.json().payload.fallback, null);
    await new Promise((resolve) => setTimeout(resolve, 20));
  }
  throw new Error('representation did not finish');
}

test('auto requests authenticate, deduplicate weak-network conversions and retain Range delivery', async () => {
  const adapter = new Adapter();
  await fixture(adapter, async (app, id, authorization) => {
    const url = `/media/representations/${id}/auto/prepare`;
    assert.equal((await app.inject({ method: 'POST', url })).statusCode, 401);
    await Promise.all(Array.from({ length: 8 }, () => app.inject({ method: 'POST', url, headers: { authorization }, payload: { network: { throughput_kbps: 80 } } })));
    const response = await ready(app, id, authorization, { throughput_kbps: 80 });
    assert.equal(response.statusCode, 200);
    assert.equal(response.json().payload.representation.profile, 'speech-saver');
    assert.equal(response.json().payload.fallback, null);
    assert.deepEqual(adapter.calls, ['speech-saver']);
    const content = response.json().payload.representation.content_url;
    const range = await app.inject({ method: 'GET', url: content, headers: { authorization, range: 'bytes=2-5' } });
    assert.equal(range.statusCode, 206);
    assert.equal(range.rawPayload.toString(), '2345');
    const again = await app.inject({ method: 'HEAD', url: content, headers: { authorization } });
    assert.equal(again.headers.etag, range.headers.etag);
    assert.equal(again.headers['content-length'], '10');
    assert.equal((await app.inject({ method: 'GET', url: content, headers: { authorization, range: 'bytes=20-' } })).statusCode, 416);
    // An already cached emergency rendition avoids waiting for a first 96 kbps encode.
    const start = await ready(app, id, authorization);
    assert.equal(start.json().payload.representation.profile, 'speech-saver');
    const original = await app.inject({ method: 'GET', url: `/media/download/${id}`, headers: { authorization } });
    assert.equal(original.rawPayload.toString(), '0123456789');
  });
});

test('missing transcoder reports unavailable without an original-file fallback', async () => {
  await fixture(new Adapter(false), async (app, id, authorization) => {
    const response = await ready(app, id, authorization);
    assert.equal(response.statusCode, 503);
    assert.equal(response.json().payload.fallback, null);
    assert.match(response.json().payload.message, /FFmpeg/);
  });
});

test('stable upgrades wait for the chosen rendition instead of getting stuck on a cached emergency copy', async () => {
  await fixture(new Adapter(), async (app, id, authorization) => {
    await ready(app, id, authorization, { throughput_kbps: 80 });
    for (const [previous, expected] of [['speech-saver', 'data-saver'], ['data-saver', 'balanced']]) {
      const hints = { current_profile: previous, throughput_kbps: 500, stable_seconds: 60 };
      const first = await app.inject({ method: 'POST', url: `/media/representations/${id}/auto/prepare`,
        headers: { authorization }, payload: { network: hints } });
      assert.equal(first.json().payload.selected_profile, expected);
      assert.notEqual(first.json().payload.representation?.profile, 'speech-saver');
      const response = await ready(app, id, authorization, hints);
      assert.equal(response.json().payload.representation.profile, expected);
    }
    const weakAgain = await ready(app, id, authorization,
      { current_profile: 'balanced', throughput_kbps: 80, rebuffer_count: 1 });
    assert.equal(weakAgain.json().payload.representation.profile, 'speech-saver');
  });
});

test('real FFmpeg produces seekable 48 kbps mono AAC and leaves the original intact', {
  skip: !process.env.QTMUSIC_TEST_FFMPEG || !process.env.QTMUSIC_TEST_FFPROBE
}, async () => {
  const adapter = new ExternalFfmpegAdapter(process.env.QTMUSIC_TEST_FFMPEG!, process.env.QTMUSIC_TEST_FFPROBE!);
  await fixture(adapter, async (app, id, authorization, directory) => {
    const response = await ready(app, id, authorization, { throughput_kbps: 75 });
    assert.equal(response.statusCode, 200);
    const artifacts = app.qt.representations.listArtifacts();
    assert.equal(artifacts.length, 1);
    const encoded = artifacts[0]!;
    const probe = spawnSync(process.env.QTMUSIC_TEST_FFPROBE!, ['-v', 'error', '-show_streams', '-of', 'json', encoded.absolutePath]);
    assert.equal(probe.status, 0);
    const audio = JSON.parse(probe.stdout.toString()).streams[0];
    assert.equal(audio.codec_name, 'aac');
    assert.equal(audio.channels, 1);
    assert.equal(audio.sample_rate, '24000');
    assert.ok(Number(audio.bit_rate) < 60000 && Number(audio.bit_rate) > 36000);
    assert.ok(encoded.fileSize < (await stat(join(directory, 'music', 'Test.wav'))).size / 10);
    const range = await app.inject({ method: 'GET', url: response.json().payload.representation.content_url,
      headers: { authorization, range: 'bytes=0-1023' } });
    assert.equal(range.statusCode, 206);
    assert.equal(range.rawPayload.length, 1024);
    assert.ok(range.rawPayload.includes(Buffer.from('ftyp')));
    assert.ok(range.rawPayload.includes(Buffer.from('moov')), 'faststart metadata precedes audio');
  }, true);
});
