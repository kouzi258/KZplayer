import type { Store } from '../../storage/store.js';
import type { MusicTagRecord, TagRecord } from '../../storage/types.js';
import type { TagRepository } from './tagRepository.js';
import {
  MAX_PRIMARY_TAGS,
  TagDomainError,
  normalizeTagTitle,
  type CanonicalTag,
  type SongTagAssignment,
  type TagAlias
} from './tagTypes.js';

function canonical(row: TagRecord): CanonicalTag {
  const normalized = normalizeTagTitle(row.title);
  return {
    tagKey: row.tagKey,
    title: normalized.title,
    normalizedTitle: row.normalizedTitle || normalized.normalizedTitle,
    description: row.description ?? '',
    color: row.color ?? '',
    status: row.status ?? 'active',
    createdByAccountId: row.createdByAccountId ?? '',
    mergedIntoTagKey: row.mergedIntoTagKey ?? '',
    createdAt: row.createdAt,
    updatedAt: row.updatedAt || row.createdAt
  };
}

function assignment(row: MusicTagRecord): SongTagAssignment {
  return {
    musicId: row.musicId,
    tagKey: row.tagKey,
    prominence: row.prominence ?? 'secondary',
    weight: row.weight,
    source: row.source ?? 'migration',
    createdAt: row.createdAt,
    updatedAt: row.updatedAt || row.createdAt
  };
}

function mergeAssignments(
  rows: MusicTagRecord[],
  sourceKey: string,
  targetKey: string,
  at: string
): MusicTagRecord[] {
  const result = rows.filter((row) => row.tagKey !== sourceKey);
  for (const source of rows.filter((row) => row.tagKey === sourceKey)) {
    const target = result.find((row) =>
      row.musicId === source.musicId && row.tagKey === targetKey);
    if (target) {
      target.prominence = target.prominence === 'primary' || source.prominence === 'primary'
        ? 'primary' : 'secondary';
      target.weight = Math.max(target.weight, source.weight);
      target.updatedAt = at;
    } else {
      result.push({ ...source, tagKey: targetKey, updatedAt: at });
    }
  }
  return result;
}

export class LegacyTagRepository implements TagRepository {
  constructor(private readonly store: Store) {}

  async initialize(): Promise<void> {
    await this.store.update((data) => {
      data.tagAliases ??= [];
      data.tagProposals ??= [];
      for (const row of data.tags) {
        const normalized = normalizeTagTitle(row.title);
        row.title = normalized.title;
        row.normalizedTitle = normalized.normalizedTitle;
        row.status ??= 'active';
        row.createdByAccountId ??= '';
        row.mergedIntoTagKey ??= '';
        row.updatedAt ||= row.createdAt;
      }

      const groups = new Map<string, TagRecord[]>();
      for (const row of data.tags.filter((tag) => tag.status === 'active')) {
        const key = row.normalizedTitle!;
        groups.set(key, [...(groups.get(key) ?? []), row]);
      }
      for (const rows of groups.values()) {
        if (rows.length < 2) continue;
        rows.sort((left, right) => left.createdAt.localeCompare(right.createdAt)
          || left.tagKey.localeCompare(right.tagKey));
        const target = rows[0]!;
        for (const source of rows.slice(1)) {
          data.musicTags = mergeAssignments(
            data.musicTags, source.tagKey, target.tagKey, target.updatedAt);
          data.tagAliases = data.tagAliases.map((alias) =>
            alias.tagKey === source.tagKey ? { ...alias, tagKey: target.tagKey } : alias);
          source.status = 'merged';
          source.mergedIntoTagKey = target.tagKey;
        }
      }

      const byMusic = new Map<string, MusicTagRecord[]>();
      for (const row of data.musicTags) {
        row.source ??= 'migration';
        row.updatedAt ||= row.createdAt;
        byMusic.set(row.musicId, [...(byMusic.get(row.musicId) ?? []), row]);
      }
      for (const rows of byMusic.values()) {
        const explicitPrimary = rows
          .filter((row) => row.prominence === 'primary')
          .sort((left, right) => right.weight - left.weight
            || left.tagKey.localeCompare(right.tagKey));
        explicitPrimary.slice(MAX_PRIMARY_TAGS).forEach((row) => {
          row.prominence = 'secondary';
        });
        let slots = MAX_PRIMARY_TAGS - Math.min(explicitPrimary.length, MAX_PRIMARY_TAGS);
        const unclassified = rows
          .filter((row) => !row.prominence)
          .sort((left, right) => right.weight - left.weight
            || left.tagKey.localeCompare(right.tagKey));
        for (const row of unclassified) {
          row.prominence = slots-- > 0 ? 'primary' : 'secondary';
        }
      }
    });
  }

  async listTags(includeInactive: boolean): Promise<CanonicalTag[]> {
    return (await this.store.tags()).map(canonical)
      .filter((tag) => includeInactive || tag.status === 'active')
      .sort((left, right) => left.title.localeCompare(right.title));
  }

  async findTag(tagKey: string): Promise<CanonicalTag | null> {
    const row = (await this.store.tags()).find((tag) => tag.tagKey === tagKey.trim());
    return row ? canonical(row) : null;
  }

  async findByNormalizedTitle(normalizedTitle: string): Promise<CanonicalTag | null> {
    const row = (await this.store.tags()).find((tag) =>
      tag.status !== 'disabled' && tag.status !== 'merged'
      && (tag.normalizedTitle || normalizeTagTitle(tag.title).normalizedTitle) === normalizedTitle);
    return row ? canonical(row) : null;
  }

  async findByAlias(aliasNormalized: string): Promise<CanonicalTag | null> {
    const data = await this.store.read();
    const alias = data.tagAliases.find((row) => row.aliasNormalized === aliasNormalized);
    const row = alias && data.tags.find((tag) => tag.tagKey === alias.tagKey);
    return row ? canonical(row) : null;
  }

  async saveTag(tag: CanonicalTag): Promise<CanonicalTag> {
    return this.store.update((data) => {
      const conflict = data.tags.find((row) => row.tagKey !== tag.tagKey
        && row.status !== 'disabled' && row.status !== 'merged'
        && (row.normalizedTitle || normalizeTagTitle(row.title).normalizedTitle)
          === tag.normalizedTitle);
      if (conflict) {
        throw new TagDomainError('tag_title_conflict', 'active tag title already exists', 409);
      }
      const index = data.tags.findIndex((row) => row.tagKey === tag.tagKey);
      if (index >= 0) data.tags[index] = { ...tag };
      else data.tags.push({ ...tag });
      return structuredClone(tag);
    });
  }

  async disableTag(tagKey: string, _actorId: string, at: string): Promise<CanonicalTag> {
    return this.store.update((data) => {
      const row = data.tags.find((tag) => tag.tagKey === tagKey.trim());
      if (!row) throw new TagDomainError('tag_not_found', 'tag not found', 404);
      row.status = 'disabled';
      row.updatedAt = at;
      return canonical(row);
    });
  }

  async mergeTag(
    sourceKey: string,
    targetKey: string,
    actorId: string,
    at: string
  ): Promise<CanonicalTag> {
    if (sourceKey === targetKey) {
      throw new TagDomainError('invalid_tag_merge', 'source and target tags must differ');
    }
    return this.store.update((data) => {
      const source = data.tags.find((tag) => tag.tagKey === sourceKey);
      const target = data.tags.find((tag) => tag.tagKey === targetKey);
      if (!source || !target || target.status !== 'active') {
        throw new TagDomainError('tag_not_found', 'active source and target tags are required', 404);
      }
      data.musicTags = mergeAssignments(data.musicTags, sourceKey, targetKey, at);
      data.tagAliases = data.tagAliases.map((alias) =>
        alias.tagKey === sourceKey ? { ...alias, tagKey: targetKey } : alias);
      const sourceNormalized = source.normalizedTitle
        || normalizeTagTitle(source.title).normalizedTitle;
      const alias = data.tagAliases.find((row) => row.aliasNormalized === sourceNormalized);
      if (alias) alias.tagKey = targetKey;
      else data.tagAliases.push({
        aliasNormalized: sourceNormalized,
        tagKey: targetKey,
        displayTitle: source.title,
        createdByAccountId: actorId,
        createdAt: at
      });
      source.status = 'merged';
      source.mergedIntoTagKey = targetKey;
      source.updatedAt = at;
      return canonical(source);
    });
  }

  async aliasesFor(tagKey: string): Promise<TagAlias[]> {
    const data = await this.store.read();
    return data.tagAliases.filter((alias) => alias.tagKey === tagKey)
      .map((alias) => ({ ...alias }));
  }

  async assignmentsForSong(musicId: string): Promise<SongTagAssignment[]> {
    return (await this.store.musicTags()).filter((row) => row.musicId === musicId)
      .map(assignment)
      .sort((left, right) => left.prominence.localeCompare(right.prominence)
        || right.weight - left.weight || left.tagKey.localeCompare(right.tagKey));
  }

  async assignmentsForTag(
    tagKey: string,
    limit: number,
    offset: number
  ): Promise<SongTagAssignment[]> {
    return (await this.store.musicTags()).filter((row) => row.tagKey === tagKey)
      .map(assignment)
      .sort((left, right) => right.weight - left.weight
        || left.musicId.localeCompare(right.musicId))
      .slice(offset, offset + limit);
  }

  async setAssignment(input: SongTagAssignment): Promise<SongTagAssignment> {
    return this.store.update((data) => {
      const tag = data.tags.find((row) => row.tagKey === input.tagKey);
      if (!tag || tag.status === 'disabled' || tag.status === 'merged') {
        throw new TagDomainError('tag_not_found', 'active tag not found', 404);
      }
      const existing = data.musicTags.find((row) =>
        row.musicId === input.musicId && row.tagKey === input.tagKey);
      const primaryCount = data.musicTags.filter((row) =>
        row.musicId === input.musicId && row.tagKey !== input.tagKey
        && row.prominence === 'primary').length;
      if (input.prominence === 'primary' && primaryCount >= MAX_PRIMARY_TAGS) {
        throw new TagDomainError(
          'too_many_primary_tags',
          `a song may have at most ${MAX_PRIMARY_TAGS} primary tags`,
          409
        );
      }
      if (existing) Object.assign(existing, input, { createdAt: existing.createdAt });
      else data.musicTags.push({ ...input });
      return structuredClone(input);
    });
  }

  async removeAssignment(musicId: string, tagKey: string): Promise<void> {
    await this.store.update((data) => {
      data.musicTags = data.musicTags.filter((row) =>
        row.musicId !== musicId || row.tagKey !== tagKey);
    });
  }
}
