import assert from 'node:assert/strict';
import { mkdtemp, mkdir, rm, writeFile } from 'node:fs/promises';
import { join } from 'node:path';
import { tmpdir } from 'node:os';
import test from 'node:test';
import { DefaultMediaCatalog } from '../src/catalog/mediaCatalog.js';
import { MediaCatalogScanner } from '../src/catalog/mediaCatalogScanner.js';
import { SqliteMediaCatalogRepository } from '../src/catalog/sqlite/sqliteMediaCatalogRepository.js';

test('scanner discovers nested audio and ignores unrelated files', async () => {
  const root = await mkdtemp(join(tmpdir(), 'qtmusic-catalog-scanner-'));
  try {
    await mkdir(join(root, 'Album', 'Disc 1'), { recursive: true });
    await writeFile(join(root, 'Album', 'Disc 1', 'Artist - Song.mp3'), Buffer.from('audio'));
    await writeFile(join(root, 'Album', 'cover.jpg'), Buffer.from('image'));
    const observations = await new MediaCatalogScanner(root).scan();
    assert.equal(observations.length, 1);
    assert.equal(observations[0].relativePath, 'Album/Disc 1/Artist - Song.mp3');
    assert.equal(observations[0].artist, 'Artist');
    assert.equal(observations[0].title, 'Song');
    assert.equal(observations[0].album, 'Disc 1');
  } finally {
    await rm(root, { recursive: true, force: true });
  }
});

test('failed scan keeps the last successful catalog intact', async () => {
  const parent = await mkdtemp(join(tmpdir(), 'qtmusic-catalog-failure-'));
  const root = join(parent, 'music');
  const repository = new SqliteMediaCatalogRepository(join(parent, 'catalog.db'));
  await mkdir(root, { recursive: true });
  await writeFile(join(root, 'Song.mp3'), Buffer.from('audio'));
  const catalog = new DefaultMediaCatalog(repository, new MediaCatalogScanner(root), 1);
  try {
    const initial = await catalog.initialize();
    assert.equal(initial?.available, 1);
    await rm(root, { recursive: true, force: true });
    await assert.rejects(() => catalog.reconcile());
    const snapshot = await repository.snapshot(20, 0);
    assert.equal(snapshot.revision, 1);
    assert.equal(snapshot.total, 1);
  } finally {
    await catalog.close();
    await rm(parent, { recursive: true, force: true });
  }
});
