// Run after pnpm build. All measurements use an isolated temporary catalog.
import { mkdtemp, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { SqliteMediaCatalogRepository } from '../dist/catalog/sqlite/sqliteMediaCatalogRepository.js';
import { catalogContentHash, catalogMediaId } from '../dist/catalog/catalogIdentity.js';
import { MediaCatalogScanner } from '../dist/catalog/mediaCatalogScanner.js';
import { DefaultMediaCatalog } from '../dist/catalog/mediaCatalog.js';
import { writeFile, mkdir } from 'node:fs/promises';
const dir = await mkdtemp(join(tmpdir(), 'qtmusic-bench-'));
const repo = new SqliteMediaCatalogRepository(join(dir, 'bench.db'));
const count = Number(process.argv[2] || 30000);
const sample = async (label, fn, n = 1) => {
  const start = performance.now();
  for (let i = 0; i < n; i++) await fn(i);
  console.log(label, ((performance.now() - start) / n).toFixed(2), 'ms');
};
try {
  const tracks = Array.from({ length: count }, (_, i) => ({
    mediaId: catalogMediaId(i + '.mp3'),
    relativePath: i + '.mp3',
    title: 'Song ' + i,
    artist: 'Artist ' + (i % 30),
    album: 'Collection ' + (i % 83),
    durationMs: 0,
    fileSize: 1000,
    contentType: 'audio/mpeg',
    modifiedMs: 1,
    lastModified: new Date(1).toISOString(),
    versionTag: 'f'.repeat(64),
    contentHash: 'e'.repeat(64),
    quality: 'mp3'
  }));
  await repo.initialize();
  console.log('synthetic tracks', count);
  await sample('initial snapshot write', () => repo.reconcile(tracks));
  await sample('100-row deep page', () => repo.snapshot(100, Math.floor(count * 0.8)), 30);
  await sample('substring search', () => repo.search('ong 21', 50, 0), 15);
  await repo.close();
  const music = join(dir, 'music');
  await mkdir(music);
  const bytes = Buffer.alloc(256 * 1024, 3);
  for (let i = 0; i < 512; i++) await writeFile(join(music, i + '.mp3'), bytes);
  const small = new DefaultMediaCatalog(
    new SqliteMediaCatalogRepository(join(dir, 'scan.db')),
    new MediaCatalogScanner(music),
    60000
  );
  try {
    if (!(await small.initialize())) throw Error('scan failed');
    await sample('512 audio files (128 MiB), unchanged', () => small.reconcile(), 3);
    await writeFile(join(music, '27.mp3'), Buffer.alloc(bytes.length, 4));
    await sample('one file changed', () => small.reconcile());
    if (
      (await small.findById(catalogMediaId('27.mp3')))?.contentHash !==
      (await catalogContentHash(join(music, '27.mp3')))
    )
      throw Error('stale content');
    console.log(small.status());
  } finally {
    await small.close();
  }
} finally {
  await repo.close();
  await rm(dir, { recursive: true, force: true });
}
