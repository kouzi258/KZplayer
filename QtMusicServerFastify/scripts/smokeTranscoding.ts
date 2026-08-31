import assert from 'node:assert/strict';
import { mkdtemp, mkdir, rm, writeFile } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { buildApp } from '../src/app.js';

function silentWave(milliseconds = 250): Buffer {
  const sampleRate = 8000;
  const samples = Math.floor(sampleRate * milliseconds / 1000);
  const dataSize = samples * 2;
  const buffer = Buffer.alloc(44 + dataSize);
  buffer.write('RIFF', 0); buffer.writeUInt32LE(36 + dataSize, 4); buffer.write('WAVE', 8);
  buffer.write('fmt ', 12); buffer.writeUInt32LE(16, 16); buffer.writeUInt16LE(1, 20);
  buffer.writeUInt16LE(1, 22); buffer.writeUInt32LE(sampleRate, 24);
  buffer.writeUInt32LE(sampleRate * 2, 28); buffer.writeUInt16LE(2, 32);
  buffer.writeUInt16LE(16, 34); buffer.write('data', 36); buffer.writeUInt32LE(dataSize, 40);
  return buffer;
}

const directory = await mkdtemp(join(tmpdir(), 'qtmusic-transcoding-smoke-'));
await mkdir(join(directory, 'music'), { recursive: true });
await writeFile(join(directory, 'music', 'Smoke - Silence.wav'), silentWave());
Object.assign(process.env, {
  QTMUSIC_DATA_DIR: directory,
  QTMUSIC_STORAGE_DRIVER: 'json',
  QTMUSIC_PUBLIC_BASE_URL: 'https://127.0.0.1:9001',
  QTMUSIC_TRANSCODING_ENABLED: 'true',
  QTMUSIC_REPRESENTATIONS_MAX_BYTES: String(16 * 1024 * 1024),
  QTMUSIC_REPRESENTATIONS_MIN_FREE_BYTES: '0'
});

const { app, pairing, representations } = await buildApp();
try {
  if (!representations.toolsReady()) {
    console.log('SKIP: FFmpeg/FFprobe are not available; fake-adapter tests remain mandatory.');
    process.exitCode = 0;
  } else {
    const { code } = pairing.issueCode();
    const pair = await app.inject({ method: 'POST', url: '/connection/pair', payload: {
      code, deviceId: 'transcoding-smoke', displayName: 'Transcoding Smoke', protocolVersion: 1
    }});
    assert.equal(pair.statusCode, 200);
    const headers = { authorization: `Bearer ${pair.json().payload.token as string}` };
    const snapshot = await app.inject({ method: 'GET', url: '/catalog/snapshot', headers });
    const mediaId = snapshot.json().payload.list[0].music_id as string;
    const prepare = await app.inject({
      method: 'POST', url: `/media/representations/${mediaId}/data-saver/prepare`, headers
    });
    assert.equal(prepare.statusCode, 202);
    let ready = false;
    for (let attempt = 0; attempt < 100 && !ready; attempt += 1) {
      await new Promise((resolve) => setTimeout(resolve, 100));
      ready = (await app.inject({
        method: 'GET', url: `/media/representations/${mediaId}/data-saver`, headers
      })).statusCode === 200;
    }
    assert.equal(ready, true, 'transcoded representation did not become ready');
    const range = await app.inject({
      method: 'GET', url: `/media/representations/${mediaId}/data-saver/content`,
      headers: { ...headers, range: 'bytes=0-31' }
    });
    assert.equal(range.statusCode, 206);
    assert.equal(range.headers['content-type'], 'audio/mp4');
    assert.equal(range.rawPayload.length, 32);
    console.log('QtMusic real FFmpeg representation smoke passed');
  }
} finally {
  await app.close();
  await rm(directory, { recursive: true, force: true });
}
