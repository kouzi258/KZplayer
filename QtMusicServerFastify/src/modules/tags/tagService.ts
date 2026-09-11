import type { CatalogTrack } from '../../catalog/catalogTypes.js';
import type { TagCatalogService } from './tagCatalogService.js';
import type { TrackTagService } from './trackTagService.js';
import type {
  CanonicalTag,
  SongTagAssignment,
  TagProminence
} from './tagTypes.js';

export class TagService {
  constructor(
    private readonly catalog: TagCatalogService,
    private readonly trackTags: TrackTagService
  ) {}

  list(): Promise<CanonicalTag[]> {
    return this.catalog.list(false);
  }

  music(tagKey: string, limit: number, offset: number): Promise<CatalogTrack[]> {
    return this.trackTags.musicForTag(tagKey, limit, offset);
  }

  tagsForMusic(musicId: string): Promise<Array<{
    tag: CanonicalTag;
    assignment: SongTagAssignment;
  }>> {
    return this.trackTags.forSong(musicId);
  }

  upsert(input: {
    tagKey?: string;
    title: string;
    description?: string;
    color?: string;
    actorId: string;
  }): Promise<CanonicalTag> {
    return this.catalog.createOrUpdate(input);
  }

  link(input: {
    musicId: string;
    tagKey: string;
    prominence: TagProminence;
    weight?: number;
    actorId: string;
  }): Promise<SongTagAssignment> {
    return this.trackTags.assign(input);
  }

  unlink(musicId: string, tagKey: string): Promise<void> {
    return this.trackTags.unassign(musicId, tagKey);
  }

  payload(tag: CanonicalTag): Record<string, unknown> {
    return {
      tag_key: tag.tagKey,
      title: tag.title,
      description: tag.description,
      color: tag.color,
      status: tag.status,
      created_at: tag.createdAt,
      updated_at: tag.updatedAt
    };
  }

  assignedPayload(tag: CanonicalTag, assignment: SongTagAssignment): Record<string, unknown> {
    return {
      ...this.payload(tag),
      prominence: assignment.prominence,
      weight: assignment.weight,
      source: assignment.source
    };
  }
}
