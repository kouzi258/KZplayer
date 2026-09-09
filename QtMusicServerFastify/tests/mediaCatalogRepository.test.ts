import assert from 'node:assert/strict';
import { mkdtemp, rm } from 'node:fs/promises';
import { join } from 'node:path';
import { tmpdir } from 'node:os';
import test from 'node:test';
import type { CatalogObservation } from '../src/catalog/catalogTypes.js';
import { SqliteMediaCatalogRepository } from '../src/catalog/sqlite/sqliteMediaCatalogRepository.js';

function observation(mediaId: string, relativePath: string, versionTag = 'v1'): CatalogObservation {
  return {
    mediaId,
    relativePath,
    title: relativePath.replace(/\.[^.]+$/, ''),
    artist: '',
    album: '',
    durationMs: 0,
    fileSize: versionTag === 'v1' ? 100 : 120,
    contentType: 'audio/mpeg',
    modifiedMs: versionTag === 'v1' ? 1000 : 2000,
    lastModified: versionTag === 'v1' ? '2026-01-01T00:00:01.000Z' : '2026-01-01T00:00:02.000Z',
    versionTag,
    contentHash: versionTag.padEnd(64, '0'),
    quality: 'mp3'
  };
}

test('reconcile advances revision only for observable changes', async () => {
  const directory = await mkdtemp(join(tmpdir(), 'qtmusic-catalog-repository-'));
  const repository = new SqliteMediaCatalogRepository(join(directory, 'catalog.db'));
  try {
    await repository.initialize();
    const first = await repository.reconcile([
      observation('a', 'disc/a.mp3'),
      observation('b', 'disc/b.mp3')
    ]);
    assert.deepEqual(first, {
      revision: 1,
      changed: true,
      inserted: 2,
      updated: 0,
      removed: 0,
      available: 2
    });

    const unchanged = await repository.reconcile([
      observation('a', 'disc/a.mp3'),
      observation('b', 'disc/b.mp3')
    ]);
    assert.equal(unchanged.revision, 1);
    assert.equal(unchanged.changed, false);

    const changed = await repository.reconcile([
      observation('a', 'disc/a.mp3', 'v2')
    ]);
    assert.equal(changed.revision, 2);
    assert.equal(changed.updated, 1);
    assert.equal(changed.removed, 1);
    assert.equal(changed.available, 1);

    const snapshot = await repository.snapshot(20, 0);
    assert.equal(snapshot.revision, 2);
    assert.deepEqual(snapshot.tracks.map((track) => track.mediaId), ['a']);

    const changes = await repository.changesSince(0, 20);
    assert.equal(changes.currentRevision, 2);
    assert.deepEqual(
      changes.changes.map((change) => [change.revision, change.kind, change.mediaId]),
      [[1, 'upsert', 'a'], [1, 'upsert', 'b'], [2, 'upsert', 'a'], [2, 'remove', 'b']]
    );
  } finally {
    await repository.close();
    await rm(directory, { recursive: true, force: true });
  }
});

test('changes paging preserves revision and sequence order', async () => {
  const directory = await mkdtemp(join(tmpdir(), 'qtmusic-catalog-paging-'));
  const repository = new SqliteMediaCatalogRepository(join(directory, 'catalog.db'));
  try {
    await repository.initialize();
    await repository.reconcile([
      observation('a', 'a.mp3'),
      observation('b', 'b.mp3'),
      observation('c', 'c.mp3')
    ]);
    await repository.reconcile([
      observation('a', 'a.mp3', 'v2'),
      observation('b', 'b.mp3'),
      observation('c', 'c.mp3')
    ]);
    const first = await repository.changesSince(0, 2);
    assert.equal(first.hasMore, true);
    assert.equal(first.toRevision, 1);
    assert.deepEqual(first.changes.map((change) => change.sequence), [0, 1, 2]);
    const second = await repository.changesSince(first.toRevision, 2);
    assert.equal(second.hasMore, false);
    assert.equal(second.toRevision, 2);
    assert.deepEqual(second.changes.map((change) => change.mediaId), ['a']);
  } finally {
    await repository.close();
    await rm(directory, { recursive: true, force: true });
  }
});
