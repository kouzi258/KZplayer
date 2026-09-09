import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { mkdtemp, mkdir, rm, utimes, writeFile } from 'node:fs/promises';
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

test('scanner hashes exact bytes even when metadata, size, and modified time match', async () => {
  const root = await mkdtemp(join(tmpdir(), 'qtmusic-catalog-hash-'));
  const path = join(root, 'Artist - Song.mp3');
  const modifiedAt = new Date('2026-01-02T03:04:05.000Z');
  try {
    await writeFile(path, Buffer.from('aaaa'));
    await utimes(path, modifiedAt, modifiedAt);
    const scanner = new MediaCatalogScanner(root);
    const first = (await scanner.scan())[0];

    await writeFile(path, Buffer.from('bbbb'));
    await utimes(path, modifiedAt, modifiedAt);
    const second = (await scanner.scan())[0];

    assert.equal(first.title, second.title);
    assert.equal(first.artist, second.artist);
    assert.equal(first.fileSize, second.fileSize);
    assert.equal(first.modifiedMs, second.modifiedMs);
    assert.equal(first.contentHash, createHash('sha256').update('aaaa').digest('hex'));
    assert.equal(second.contentHash, createHash('sha256').update('bbbb').digest('hex'));
    assert.notEqual(first.contentHash, second.contentHash);
  } finally {
    await rm(root, { recursive: true, force: true });
  }
});
