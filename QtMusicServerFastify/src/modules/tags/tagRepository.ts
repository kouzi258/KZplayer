import type { ExecuteValues } from 'mysql2/promise';
import type {
  CanonicalTag,
  SongTagAssignment,
  TagAlias
} from './tagTypes.js';

export interface TagSqlConnection {
  execute(sql: string, values?: ExecuteValues): Promise<[unknown, unknown]>;
  beginTransaction(): Promise<void>;
  commit(): Promise<void>;
  rollback(): Promise<void>;
  release(): void;
}

export interface TagSqlPool {
  execute(sql: string, values?: ExecuteValues): Promise<[unknown, unknown]>;
  getConnection(): Promise<TagSqlConnection>;
}

export interface TagRepository {
  initialize(): Promise<void>;
  listTags(includeInactive: boolean): Promise<CanonicalTag[]>;
  findTag(tagKey: string): Promise<CanonicalTag | null>;
  findByNormalizedTitle(normalizedTitle: string): Promise<CanonicalTag | null>;
  findByAlias(aliasNormalized: string): Promise<CanonicalTag | null>;
  saveTag(tag: CanonicalTag): Promise<CanonicalTag>;
  disableTag(tagKey: string, actorId: string, at: string): Promise<CanonicalTag>;
  mergeTag(
    sourceKey: string,
    targetKey: string,
    actorId: string,
    at: string
  ): Promise<CanonicalTag>;
  aliasesFor(tagKey: string): Promise<TagAlias[]>;
  assignmentsForSong(musicId: string): Promise<SongTagAssignment[]>;
  assignmentsForTag(tagKey: string, limit: number, offset: number): Promise<SongTagAssignment[]>;
  setAssignment(input: SongTagAssignment): Promise<SongTagAssignment>;
  removeAssignment(musicId: string, tagKey: string): Promise<void>;
}
