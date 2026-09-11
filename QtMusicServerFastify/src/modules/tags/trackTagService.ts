import type { MediaCatalog } from '../../catalog/mediaCatalog.js';
import type { CatalogTrack } from '../../catalog/catalogTypes.js';
import { nowIso } from '../../core/time.js';
import type { TagRepository } from './tagRepository.js';
import {
  TagDomainError,
  type TagAssignmentSource,
  type CanonicalTag,
  type SongTagAssignment,
  type TagProminence
} from './tagTypes.js';

export class TrackTagService {
  constructor(
    private readonly repository: TagRepository,
    private readonly catalog: MediaCatalog,
    private readonly dependencies: { now: () => string } = { now: nowIso }
  ) {}

  async forSong(musicId: string): Promise<Array<{
    tag: CanonicalTag;
    assignment: SongTagAssignment;
  }>> {
    const result: Array<{ tag: CanonicalTag; assignment: SongTagAssignment }> = [];
    for (const assignment of await this.repository.assignmentsForSong(musicId.trim())) {
      const tag = await this.repository.findTag(assignment.tagKey);
      if (tag?.status === 'active') result.push({ tag, assignment });
    }
    return result;
  }

  async musicForTag(tagKey: string, limit: number, offset: number): Promise<CatalogTrack[]> {
    const tag = await this.repository.findTag(tagKey.trim());
    if (!tag || tag.status !== 'active') return [];
    const assignments = await this.repository.assignmentsForTag(
      tag.tagKey,
      Math.max(0, limit),
      Math.max(0, offset)
    );
    return this.catalog.findMany(assignments.map((row) => row.musicId));
  }

  async assign(input: {
    musicId: string;
    tagKey: string;
    prominence: TagProminence;
    weight?: number;
    actorId: string;
    source?: TagAssignmentSource;
  }): Promise<SongTagAssignment> {
    const musicId = input.musicId.trim();
    const tagKey = input.tagKey.trim();
    if (!await this.catalog.findById(musicId)) {
      throw new TagDomainError('music_not_found', 'music not found', 404);
    }
    const tag = await this.repository.findTag(tagKey);
    if (!tag || tag.status !== 'active') {
      throw new TagDomainError('tag_not_found', 'active tag not found', 404);
    }
    const at = this.dependencies.now();
    return this.repository.setAssignment({
      musicId,
      tagKey,
      prominence: input.prominence,
      weight: input.weight ?? 0,
      source: input.source ?? 'administrator',
      createdAt: at,
      updatedAt: at
    });
  }

  unassign(musicId: string, tagKey: string): Promise<void> {
    return this.repository.removeAssignment(musicId.trim(), tagKey.trim());
  }
}
