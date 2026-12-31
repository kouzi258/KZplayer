import assert from 'node:assert/strict';
import { mkdtemp, mkdir, writeFile, readFile, rm, symlink } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import test from 'node:test';
import { buildApp } from '../src/app.js';
import { MvCatalog } from '../src/modules/mv/mvCatalog.js';

test('MV matching avoids ambiguity, survives restart and removes missing sources', async () => {
  const directory = await mkdtemp(join(tmpdir(), 'qtmusic-mv-catalog-'));
  const old = { ...process.env };
  Object.assign(process.env, { QTMUSIC_DATA_DIR: directory, QTMUSIC_STORAGE_DRIVER: 'json', QTMUSIC_TRANSCODING_ENABLED: 'false' });
  const mvDir = join(directory, 'music', 'MV_Video');
  await mkdir(mvDir, { recursive: true });
  for (const name of ['A - Same.mp3', 'B - Same.mp3', 'Singer - Unique.flac', 'Multi.mp3'])
    await writeFile(join(directory, 'music', name), name);
  for (const name of ['Same.mp4', 'Singer - Unique [MV].mp4', 'Multi.mp4', 'Multi.webm'])
    await writeFile(join(mvDir, name), name);
  const runtime = await buildApp();
  const catalog = new MvCatalog(runtime.app.qt.catalog, runtime.config);
  let second: MvCatalog | undefined;
  try {
    await catalog.initialize();
    const initial = catalog.snapshot();
    assert.equal(initial.records.length, 1);
    assert.equal(initial.records[0]!.title, 'Unique');
    const tracks = (await runtime.app.qt.catalog.snapshot(500, 0)).tracks;
    const a = tracks.find((track) => track.artist === 'A')!;
    const multi = tracks.find((track) => track.title === 'Multi')!;
    await Promise.all([catalog.refresh(true), catalog.setBinding(a.mediaId, 'Same.mp4'), catalog.setBinding(multi.mediaId, 'Multi.webm')]);
    assert.equal(catalog.snapshot().records.length, 3);
    second = new MvCatalog(runtime.app.qt.catalog, runtime.config); await second.initialize();
    assert.equal(second.forMusic(a.mediaId)?.relativePath, 'Same.mp4');
    const all = second.snapshot();
    const page = second.page(2, 1);
    assert.equal(page.total, 3);
    assert.equal(page.revision, all.revision);
    assert.deepEqual(page.records, all.records.slice(1));
    assert.deepEqual(second.page(2, 3).records, []);
    const oldId = second.forMusic(a.mediaId)!.mvId;
    assert.equal(second.byId(oldId)?.musicId, a.mediaId);
    assert.equal(second.forMusic(multi.mediaId)?.relativePath, 'Multi.webm');
    await rm(join(mvDir, 'Same.mp4')); await second.refresh(true);
    assert.equal(second.forMusic(a.mediaId), null);
    assert.equal(second.byId(oldId), null);
    assert.notEqual(second.page(2, 0).revision, all.revision);
    // A newly published video becomes available without changing the audio catalog revision.
    await writeFile(join(mvDir, 'A - Same.mp4'), 'new video');
    await second.setBinding(a.mediaId, undefined);
    assert.equal(second.forMusic(a.mediaId)?.relativePath, 'A - Same.mp4');
    const manifest = join(directory, 'mv-bindings.json');
    // Two catalog instances can have different in-memory snapshots.
    await catalog.setBinding(multi.mediaId, null);
    assert.deepEqual(JSON.parse(await readFile(manifest, 'utf8')).bindings, { [multi.mediaId]: null });
    await catalog.refresh(true);
    assert.equal(catalog.forMusic(a.mediaId)?.relativePath, 'A - Same.mp4');
    const outside = join(directory, 'outside.mp4'); await writeFile(outside, 'private');
    try {
      await symlink(outside, join(mvDir, 'linked.mp4'), 'file');
      await second.refresh(true);
      await assert.rejects(second.setBinding(a.mediaId, 'linked.mp4'));
      assert.ok(!second.adminSnapshot().files.some((file) => file.relativePath === 'linked.mp4'));
    } catch (error) { if ((error as NodeJS.ErrnoException).code !== 'EPERM') throw error; }
    // Never replace a damaged manifest with the last in-memory snapshot.
    await writeFile(manifest, '{"version":1,');
    await assert.rejects(catalog.setBinding(a.mediaId, null));
    assert.equal(await readFile(manifest, 'utf8'), '{"version":1,');
    assert.equal(catalog.forMusic(a.mediaId)?.relativePath, 'A - Same.mp4');
  } finally {
    await second?.close(); await catalog.close(); await runtime.app.close();
    for (const key of Object.keys(process.env)) if (!(key in old)) delete process.env[key];
    Object.assign(process.env, old); await rm(directory, { recursive: true, force: true });
  }
});
