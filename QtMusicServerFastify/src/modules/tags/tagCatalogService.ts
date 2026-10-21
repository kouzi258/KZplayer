import { stableId } from '../../core/ids.js';
import { nowIso } from '../../core/time.js';
import type { TagRepository } from './tagRepository.js';
import {
  TagDomainError,
  normalizeTagTitle,
  type CanonicalTag
} from './tagTypes.js';

export class TagCatalogService {
  constructor(
    private readonly repository: TagRepository,
    private readonly dependencies: { now: () => string } = { now: nowIso }
  ) {}

  list(includeInactive = false): Promise<CanonicalTag[]> {
    return this.repository.listTags(includeInactive);
  }

  async createOrUpdate(input: {
    tagKey?: string;
    title: string;
    description?: string;
    color?: string;
    actorId: string;
  }): Promise<CanonicalTag> {
    const normalized = normalizeTagTitle(input.title);
    const byTitle = await this.repository.findByNormalizedTitle(normalized.normalizedTitle);
    const requestedKey = input.tagKey?.trim();
    const byKey = requestedKey ? await this.repository.findTag(requestedKey) : null;
    const existing = byTitle ?? byKey;
    const at = this.dependencies.now();
    if (existing) {
      if (existing.status !== 'active') {
        throw new TagDomainError('tag_not_active', 'tag is not active', 409);
      }
      return this.repository.saveTag({
        ...existing,
        ...normalized,
        description: input.description?.trim() ?? existing.description,
        color: input.color?.trim() ?? existing.color,
        updatedAt: at
      });
    }
    return this.repository.saveTag({
      tagKey: (requestedKey || stableId(normalized.normalizedTitle)).slice(0, 96),
      ...normalized,
      description: input.description?.trim() ?? '',
      color: input.color?.trim() ?? '',
      status: 'active',
      createdByAccountId: input.actorId.trim(),
      mergedIntoTagKey: '',
      createdAt: at,
      updatedAt: at
    });
  }

  disable(tagKey: string, actorId: string): Promise<CanonicalTag> {
    return this.repository.disableTag(tagKey.trim(), actorId.trim(), this.dependencies.now());
  }

  merge(sourceKey: string, targetKey: string, actorId: string): Promise<CanonicalTag> {
    return this.repository.mergeTag(
      sourceKey.trim(), targetKey.trim(), actorId.trim(), this.dependencies.now());
  }

  async resolve(input: string): Promise<CanonicalTag | null> {
    const key = input.trim();
    if (!key) return null;
    const byKey = await this.repository.findTag(key);
    if (byKey?.status === 'active') return byKey;
    const normalized = normalizeTagTitle(key).normalizedTitle;
    return await this.repository.findByNormalizedTitle(normalized)
      ?? this.repository.findByAlias(normalized);
  }
}
