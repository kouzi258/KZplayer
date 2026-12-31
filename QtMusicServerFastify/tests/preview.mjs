// Local-only fixtures. No client API listener and no credentials from a live server.
import { mkdtemp, mkdir, rm, writeFile } from 'node:fs/promises';
import { join } from 'node:path';
import { tmpdir } from 'node:os';
import { generateKeyPairSync, randomBytes } from 'node:crypto';
import { startGateway } from '../deployment/admin-gateway.mjs';
import { buildApp } from '../dist/app.js';
import { buildAdminApp } from '../dist/admin/adminApp.js';
import { loadConfig } from '../dist/core/config.js';
import { LegacyUploadRepository } from '../dist/modules/upload/legacyUploadRepository.js';
import { JsonFileStore } from '../dist/storage/jsonStore.js';

async function startPreview() {
  for (const key of Object.keys(process.env)) {
    if (key.startsWith('QTMUSIC_')) delete process.env[key];
  }
  const root = await mkdtemp(join(tmpdir(), 'qtmusic-admin-preview-'));
  Object.assign(process.env, {
    QTMUSIC_STORAGE_DRIVER: 'json',
    QTMUSIC_DATA_DIR: root,
    QTMUSIC_SERVER_NAME: '本机预览 · 示例数据',
    QTMUSIC_TRANSCODING_ENABLED: 'false',
    QTMUSIC_MDNS_ENABLED: 'false',
    QTMUSIC_CATALOG_RESCAN_SECONDS: '900'
  });
  const cfg = loadConfig();
  const now = new Date().toISOString();
  await mkdir(cfg.uploadDir, { recursive: true });
  await mkdir(cfg.musicDir, { recursive: true });
  const tracks = [
    '岛屿来信',
    '海边散步',
    '月光航线',
    '匆匆入夏',
    '晚风与星辰',
    'After Rain',
    'City Lights',
    '仲夏之夜',
    '绿洲',
    '在路上',
    '留声机',
    '远行'
  ];
  const files = ['flac', 'mp3', 'flac', 'wav', 'mp3', 'flac', 'flac', 'm4a', 'mp3', 'wav', 'flac', 'mp3'];
  const artists = ['远岸', 'Echo Bay', '小岛乐团', 'North Wind', '阡陌', '清屿', '拾光', '星河'];
  const albums = ['蓝色时刻', '日落之前', '雾与风', '遥远的声音', '北纬三十度', '海岸线'];
  for (let i = 0; i < 144; i++) {
    const dir = join(cfg.musicDir, albums[i % 6]);
    await mkdir(dir, { recursive: true });
    await writeFile(
      join(
        dir,
        artists[i % 8] + ' - ' + tracks[i % 12] + (i > 11 ? ' ' + String(i) : '') + '.' + files[i % 12]
      ),
      Buffer.alloc(65536 + i * 256, i)
    );
  }
  const uploads = new LegacyUploadRepository(new JsonFileStore(join(cfg.dataDir, 'qtmusic-store.json')));
  for (let i = 0; i < 2; i++) {
    const id = 'upl_demo' + i;

    const wav = Buffer.alloc(16044);
    wav.write('RIFF');
    wav.writeUInt32LE(16036, 4);
    wav.write('WAVEfmt ', 8);
    wav.writeUInt32LE(16, 16);
    wav.writeUInt16LE(1, 20);
    wav.writeUInt16LE(1, 22);
    wav.writeUInt32LE(8000, 24);
    wav.writeUInt32LE(16000, 28);
    wav.writeUInt16LE(2, 32);
    wav.writeUInt16LE(16, 34);
    wav.write('data', 36);
    wav.writeUInt32LE(16000, 40);
    for (let j = 0; j < 8000; j++) wav.writeInt16LE(Math.round(140 * Math.sin(j / 3)), 44 + j * 2);
    await writeFile(join(cfg.uploadDir, id + '.wav'), wav);
    await uploads.create({
      uploadId: id,
      userId: 'user-test',
      username: 'test',
      originalName: ['山谷回声.wav', '夜航.wav'][i],
      storedName: id + '.wav',
      status: 'pending_review',
      createdAt: now,
      updatedAt: now,
      reviewerUserId: '',
      reviewDetail: '',
      publishedMediaId: '',
      size: wav.length
    });
  }
  const runtime = await buildApp();
  const devices = runtime.devices;
  for (const name of ['Android', 'QtMusic Desktop'])
    await devices.register({
      deviceId: 'demo-' + name.split(' ')[0],
      displayName: name,
      token: randomBytes(32).toString('hex'),
      nowMs: Date.now()
    });

  // Never decrypt or trust the real administrator's device key for a demo.
  const { publicKey, privateKey } = generateKeyPairSync('ed25519');
  const admin = buildAdminApp(runtime, publicKey).app;
  await admin.listen({ host: '127.0.0.1', port: 21642 });
  const gateway = startGateway(21643, 21642, privateKey,
    process.platform === 'win32' && !process.argv.includes('--no-browser'));
  await runtime.catalog.reconcile();
  let closing = false;
  async function close() {
    if (closing) return;
    closing = true;
    gateway.close();
    await admin.close();
    await runtime.app.close();
    await rm(root, { recursive: true, force: true });
    process.exit(0);
  }
  process.once('SIGINT', close);
  process.once('SIGTERM', close);
  setTimeout(close, 60 * 60 * 1000).unref();
}

await startPreview();
