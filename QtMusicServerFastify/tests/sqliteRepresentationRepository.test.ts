import assert from 'node:assert/strict';
import { mkdtemp, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import test from 'node:test';
import { SqliteRepresentationRepository } from '../src/modules/representations/sqliteRepresentationRepository.js';

test('representation repository persists artifacts, jobs and recovery state', async () => {
  const directory = await mkdtemp(join(tmpdir(), 'qtmusic-representation-repo-'));
  const path = join(directory, 'representations.db');
  const repository = new SqliteRepresentationRepository(path);
  try {
    repository.initialize();
    repository.saveJob({
      artifactKey: 'key', mediaId: 'media', sourceVersionTag: 'source', profile: 'high',
      state: 'running', attempts: 1, error: '', updatedAt: 1
    });
    repository.recoverInterrupted(2);
    assert.equal(repository.job('key')?.state, 'queued');
    repository.saveArtifact({
      artifactKey: 'key', mediaId: 'media', sourceVersionTag: 'source', profile: 'high',
      profileRevision: 1, absolutePath: join(directory, 'key.m4a'), fileSize: 123,
      contentType: 'audio/mp4', versionTag: 'output', createdAt: 3, lastAccessedAt: 3,
      pinned: false
    });
    assert.equal(repository.listArtifacts().length, 1);
    assert.equal(repository.setPinned('key', true), true);
    assert.equal(repository.artifact('key')?.pinned, true);
    repository.touchArtifact('key', 9);
    assert.equal(repository.artifact('key')?.lastAccessedAt, 9);
  } finally {
    repository.close();
    await rm(directory, { recursive: true, force: true });
  }
});
