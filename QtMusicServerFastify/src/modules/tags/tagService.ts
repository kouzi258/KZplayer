import { stableId } from '../../core/ids.js';
import { nowIso } from '../../core/time.js';
import type { Store } from '../../storage/store.js';
import type { MediaCatalog } from '../../catalog/mediaCatalog.js';
import type { CatalogTrack } from '../../catalog/catalogTypes.js';
import type { MusicTagRecord, TagRecord } from '../../storage/types.js';

export class TagService {
  constructor(private readonly store: Store, private readonly catalog: MediaCatalog) {}

  async list(): Promise<TagRecord[]> {
    return (await this.store.tags()).sort((a, b) => a.title.localeCompare(b.title));
  }

  async music(tagKey: string, limit: number, offset: number): Promise<CatalogTrack[]> {
    const data = await this.store.read();
    const ids = data.musicTags
      .filter((link) => link.tagKey === tagKey)
      .sort((a, b) => b.weight - a.weight)
      .map((link) => link.musicId);
    return this.catalog.findMany(ids.slice(offset, offset + limit));
  }

  async tagsForMusic(musicId: string): Promise<TagRecord[]> {
    const data = await this.store.read();
    const keys = new Set(data.musicTags.filter((link) => link.musicId === musicId).map((link) => link.tagKey));
    return data.tags.filter((tag) => keys.has(tag.tagKey));
  }

  async upsert(input: { tagKey?: string; title: string; description?: string; color?: string }): Promise<TagRecord> {
    const title = input.title.trim();
    if (!title) throw new Error('tag title is required');
    const tagKey = (input.tagKey?.trim() || stableId(title)).slice(0, 96);
    const at = nowIso();
    let result: TagRecord | undefined;
    await this.store.update((data) => {
      const existing = data.tags.find((tag) => tag.tagKey === tagKey);
      if (existing) {
        existing.title = title;
        existing.description = input.description ?? existing.description;
        existing.color = input.color ?? existing.color;
        existing.updatedAt = at;
        result = existing;
        return;
      }
      result = {
        tagKey,
        title,
        description: input.description ?? '',
        color: input.color ?? '',
        createdAt: at,
        updatedAt: at
      };
      data.tags.push(result);
    });
    return result!;
  }

  async link(input: { musicId: string; tagKey: string; weight?: number }): Promise<MusicTagRecord> {
    if (!await this.catalog.findById(input.musicId)) {
      throw new Error('music not found');
    }
    let result: MusicTagRecord | undefined;
    await this.store.update((data) => {
      if (!data.tags.some((tag) => tag.tagKey === input.tagKey)) {
        throw new Error('tag not found');
      }
      const existing = data.musicTags.find(
        (link) => link.musicId === input.musicId && link.tagKey === input.tagKey
      );
      if (existing) {
        existing.weight = input.weight ?? existing.weight;
        result = existing;
        return;
      }
      result = {
        musicId: input.musicId,
        tagKey: input.tagKey,
        weight: input.weight ?? 0,
        createdAt: nowIso()
      };
      data.musicTags.push(result);
    });
    return result!;
  }

  async unlink(musicId: string, tagKey: string): Promise<void> {
    await this.store.update((data) => {
      data.musicTags = data.musicTags.filter((link) => link.musicId !== musicId || link.tagKey !== tagKey);
    });
  }

  payload(tag: TagRecord): Record<string, unknown> {
    return {
      tag_key: tag.tagKey,
      title: tag.title,
      description: tag.description,
      color: tag.color,
      created_at: tag.createdAt,
      updated_at: tag.updatedAt
    };
  }
}
