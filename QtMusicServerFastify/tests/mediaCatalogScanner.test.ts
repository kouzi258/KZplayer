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
    await writeFile(join(root, 'From Phone.OpUs'), 'audio');
    const phone = (await new MediaCatalogScanner(root).scan()).find((row) => row.quality === 'opus');
    assert.equal(phone?.contentType, 'audio/opus');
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
    assert.notEqual(first.versionTag, second.versionTag);
    assert.equal((await scanner.scan())[0].versionTag, second.versionTag);
  } finally {
    await rm(root, { recursive: true, force: true });
  }
});

test('warm and restarted scans reuse durable stamps and detect changes, removal and restoration', async () => {
  const root = await mkdtemp(join(tmpdir(),'qt-warm-'));
  const open=()=>new DefaultMediaCatalog(
    new SqliteMediaCatalogRepository(join(root,'catalog.db')),new MediaCatalogScanner(root),60000);
  let catalog=open();
  try{
    const file=join(root,'A.mp3');
    const other=join(root,'B.flac');
    const fixed=new Date(1700000000000);
    await writeFile(file,'aaa');
    await utimes(file,fixed,fixed);
    await writeFile(other,'music');
    assert.equal((await catalog.initialize())?.inserted,2);
    const old=(await catalog.search('A',10,0)).tracks[0].contentHash;
    await catalog.close();
    catalog=open();
    assert.equal((await catalog.initialize())?.changed,false);
    assert.equal(catalog.status().reused,2);
    assert.equal(catalog.status().hashed,0);
    await writeFile(file,'bbb');
    await utimes(file,fixed,fixed);
    const edited=await catalog.reconcile();
    assert.equal(edited.updated,1);
    assert.equal(catalog.status().hashed,1);
    assert.notEqual((await catalog.search('A',10,0)).tracks[0].contentHash,old);
    await rm(other);
    assert.equal((await catalog.reconcile()).removed,1);
    assert.equal(catalog.stats().total,1);
    await writeFile(other,'music');
    assert.equal((await catalog.reconcile()).available,2);
    const full=await catalog.reconcile(true);
    assert.equal(full.changed,false);
    assert.equal(catalog.status().hashed,2);
    assert.equal(catalog.status().reused,0);
  }finally{
    await catalog.close();
    await rm(root,{recursive:true,force:true});
  }
});
