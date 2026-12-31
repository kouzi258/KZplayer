import assert from 'node:assert/strict';
import test from 'node:test';
import {
  MAX_PRIMARY_TAGS,
  TagDomainError,
  type CanonicalTag,
  normalizeTagTitle
} from '../src/modules/tags/tagTypes.js';
import { TagCatalogService } from '../src/modules/tags/tagCatalogService.js';
import { TrackTagService } from '../src/modules/tags/trackTagService.js';
import type { TagRepository } from '../src/modules/tags/tagRepository.js';

test('tag titles use NFKC, collapsed spaces, and lowercase identity', () => {
  assert.deepEqual(normalizeTagTitle('  Ｅlectronic   Pop  '), {
    title: 'Electronic Pop',
    normalizedTitle: 'electronic pop'
  });
  assert.equal(MAX_PRIMARY_TAGS, 3);
});

test('tag titles reject empty and overlong values', () => {
  assert.throws(
    () => normalizeTagTitle('  '),
    (error) => error instanceof TagDomainError && error.code === 'invalid_tag_title'
  );
  assert.throws(() => normalizeTagTitle('x'.repeat(129)), TagDomainError);
});

class MemoryTagRepository implements TagRepository {
  tags: CanonicalTag[] = [];
  assignments: Awaited<ReturnType<TagRepository['assignmentsForSong']>> = [];

  async initialize() {}
  async listTags(includeInactive: boolean) {
    return this.tags.filter((tag) => includeInactive || tag.status === 'active');
  }
  async findTag(tagKey: string) {
    return this.tags.find((tag) => tag.tagKey === tagKey) ?? null;
  }
  async findByNormalizedTitle(normalizedTitle: string) {
    return this.tags.find((tag) => tag.status === 'active'
      && tag.normalizedTitle === normalizedTitle) ?? null;
  }
  async findByAlias() { return null; }
  async saveTag(tag: CanonicalTag) {
    const index = this.tags.findIndex((row) => row.tagKey === tag.tagKey);
    if (index >= 0) this.tags[index] = tag;
    else this.tags.push(tag);
    return tag;
  }
  async disableTag(tagKey: string) {
    const tag = await this.findTag(tagKey);
    if (!tag) throw new Error('missing');
    tag.status = 'disabled';
    return tag;
  }
  async mergeTag(sourceKey: string, targetKey: string) {
    const source = await this.findTag(sourceKey);
    if (!source) throw new Error('missing');
    source.status = 'merged';
    source.mergedIntoTagKey = targetKey;
    return source;
  }
  async aliasesFor() { return []; }
  async assignmentsForSong(musicId: string) {
    return this.assignments.filter((row) => row.musicId === musicId);
  }
  async assignmentsForTag(tagKey: string, limit: number, offset: number) {
    return this.assignments.filter((row) => row.tagKey === tagKey.trim())
      .sort((a, b) => b.weight - a.weight || a.musicId.localeCompare(b.musicId))
      .slice(offset, offset + limit);
  }
  async setAssignment(input: typeof this.assignments[number]) {
    this.assignments.push(input);
    return input;
  }
  async removeAssignment(musicId: string, tagKey: string) {
    this.assignments = this.assignments.filter((row) =>
      row.musicId !== musicId || row.tagKey !== tagKey);
  }
}

test('catalog service normalizes and reuses canonical titles', async () => {
  const repository = new MemoryTagRepository();
  const service = new TagCatalogService(repository, {
    now: () => '2026-09-11T04:00:00.000Z'
  });
  const first = await service.createOrUpdate({ title: '  Jazz ', actorId: 'admin-1' });
  const repeated = await service.createOrUpdate({ title: 'Ｊａｚｚ', actorId: 'admin-1' });
  assert.equal(first.normalizedTitle, 'jazz');
  assert.equal(repeated.tagKey, first.tagKey);
  assert.equal(repository.tags.length, 1);
});

test('track service rejects missing media and missing tags', async () => {
  const repository = new MemoryTagRepository();
  const catalog = {
    findById: async (mediaId: string) => mediaId === 'song-1' ? { mediaId } : null
  };
  const service = new TrackTagService(
    repository,
    catalog as ConstructorParameters<typeof TrackTagService>[1],
    { now: () => '2026-09-11T04:00:00.000Z' }
  );
  await assert.rejects(
    service.assign({
      musicId: 'missing', tagKey: 'jazz', prominence: 'secondary', actorId: 'admin-1'
    }),
    (error) => error instanceof TagDomainError && error.code === 'music_not_found'
  );
  await assert.rejects(
    service.assign({
      musicId: 'song-1', tagKey: 'jazz', prominence: 'secondary', actorId: 'admin-1'
    }),
    (error) => error instanceof TagDomainError && error.code === 'tag_not_found'
  );
});
