import { stableId } from '../../core/ids.js';
import { activeTagUniqueIndexStatement } from '../../storage/mysql/schema.js';
import { mysqlLimit } from '../../storage/mysql/mysqlPagination.js';
import type {
  TagRepository,
  TagSqlConnection,
  TagSqlPool
} from './tagRepository.js';
import {
  MAX_PRIMARY_TAGS,
  TagDomainError,
  normalizeTagTitle,
  type CanonicalTag,
  type SongTagAssignment,
  type TagAlias,
  type TagProminence
} from './tagTypes.js';

type SqlRow = Record<string, unknown>;

const selectTags = `SELECT tag_key, title, normalized_title, description, color,
  status, created_by_account_id, merged_into_tag_key, created_at, updated_at FROM tags`;
const selectAssignments = `SELECT music_id, tag_key, prominence, weight, source,
  created_at, updated_at FROM song_tags`;

function resultRows(result: [unknown, unknown]): SqlRow[] {
  return result[0] as SqlRow[];
}

function mapTag(row: SqlRow): CanonicalTag {
  return {
    tagKey: String(row.tag_key),
    title: String(row.title),
    normalizedTitle: String(row.normalized_title ?? ''),
    description: String(row.description ?? ''),
    color: String(row.color ?? ''),
    status: row.status === 'disabled' || row.status === 'merged' ? row.status : 'active',
    createdByAccountId: String(row.created_by_account_id ?? ''),
    mergedIntoTagKey: String(row.merged_into_tag_key ?? ''),
    createdAt: String(row.created_at),
    updatedAt: String(row.updated_at ?? row.created_at)
  };
}

function mapAssignment(row: SqlRow): SongTagAssignment {
  return {
    musicId: String(row.music_id),
    tagKey: String(row.tag_key),
    prominence: row.prominence === 'primary' ? 'primary' : 'secondary',
    weight: Number(row.weight ?? 0),
    source: row.source === 'moderation' || row.source === 'administrator'
      ? row.source : 'migration',
    createdAt: String(row.created_at),
    updatedAt: String(row.updated_at ?? row.created_at)
  };
}

function mapAlias(row: SqlRow): TagAlias {
  return {
    aliasNormalized: String(row.alias_normalized),
    tagKey: String(row.tag_key),
    displayTitle: String(row.display_title),
    createdByAccountId: String(row.created_by_account_id ?? ''),
    createdAt: String(row.created_at)
  };
}

function errorCode(error: unknown): string {
  return String((error as { code?: unknown })?.code ?? '');
}

export class MySqlTagRepository implements TagRepository {
  constructor(private readonly pool: TagSqlPool) {}

  async initialize(): Promise<void> {
    const connection = await this.pool.getConnection();
    try {
      await connection.beginTransaction();
      const tags = resultRows(await connection.execute(`${selectTags} FOR UPDATE`))
        .map(mapTag);
      for (const tag of tags) {
        const normalized = normalizeTagTitle(tag.title);
        tag.title = normalized.title;
        tag.normalizedTitle = normalized.normalizedTitle;
        await connection.execute(
          `UPDATE tags SET title = ?, normalized_title = ?, updated_at = ?
           WHERE tag_key = ?`,
          [tag.title, tag.normalizedTitle, tag.updatedAt, tag.tagKey]
        );
      }

      const groups = new Map<string, CanonicalTag[]>();
      for (const tag of tags.filter((row) => row.status === 'active')) {
        groups.set(tag.normalizedTitle, [...(groups.get(tag.normalizedTitle) ?? []), tag]);
      }
      for (const rows of groups.values()) {
        if (rows.length < 2) continue;
        rows.sort((left, right) => left.createdAt.localeCompare(right.createdAt)
          || left.tagKey.localeCompare(right.tagKey));
        const target = rows[0]!;
        for (const source of rows.slice(1)) {
          await this.mergeWithinTransaction(
            connection, source, target, 'migration', target.updatedAt, false);
        }
      }

      const assignments = resultRows(await connection.execute(
        `${selectAssignments} FOR UPDATE`));
      const byMusic = new Map<string, SqlRow[]>();
      for (const row of assignments) {
        const musicId = String(row.music_id);
        byMusic.set(musicId, [...(byMusic.get(musicId) ?? []), row]);
      }
      for (const rows of byMusic.values()) {
        const explicitPrimary = rows.filter((row) => row.prominence === 'primary')
          .sort((left, right) => Number(right.weight ?? 0) - Number(left.weight ?? 0)
            || String(left.tag_key).localeCompare(String(right.tag_key)));
        const keep = new Set(explicitPrimary.slice(0, MAX_PRIMARY_TAGS)
          .map((row) => String(row.tag_key)));
        let slots = MAX_PRIMARY_TAGS - keep.size;
        const unclassified = rows.filter((row) => row.prominence == null)
          .sort((left, right) => Number(right.weight ?? 0) - Number(left.weight ?? 0)
            || String(left.tag_key).localeCompare(String(right.tag_key)));
        for (const row of rows) {
          let prominence: TagProminence;
          if (row.prominence === 'primary') {
            prominence = keep.has(String(row.tag_key)) ? 'primary' : 'secondary';
          } else if (row.prominence === 'secondary') {
            prominence = 'secondary';
          } else {
            prominence = slots-- > 0 ? 'primary' : 'secondary';
          }
          if (prominence === row.prominence && row.updated_at != null) continue;
          await connection.execute(
            `UPDATE song_tags SET prominence = ?, source = 'migration',
             updated_at = COALESCE(updated_at, created_at)
             WHERE music_id = ? AND tag_key = ?`,
            [prominence, String(row.music_id), String(row.tag_key)]
          );
        }
      }
      await connection.commit();
    } catch (error) {
      await connection.rollback();
      throw error;
    } finally {
      connection.release();
    }

    try {
      await this.pool.execute(activeTagUniqueIndexStatement);
    } catch (error) {
      if (errorCode(error) !== 'ER_DUP_KEYNAME') throw error;
    }
  }

  async listTags(includeInactive: boolean): Promise<CanonicalTag[]> {
    const where = includeInactive ? '' : " WHERE status = 'active'";
    return resultRows(await this.pool.execute(
      `${selectTags}${where} ORDER BY title, tag_key`)).map(mapTag);
  }

  async findTag(tagKey: string): Promise<CanonicalTag | null> {
    const rows = resultRows(await this.pool.execute(
      `${selectTags} WHERE tag_key = ? LIMIT 1`, [tagKey.trim()]));
    return rows[0] ? mapTag(rows[0]) : null;
  }

  async findByNormalizedTitle(normalizedTitle: string): Promise<CanonicalTag | null> {
    const rows = resultRows(await this.pool.execute(
      `${selectTags} WHERE normalized_title = ? AND status = 'active' LIMIT 1`,
      [normalizedTitle]));
    return rows[0] ? mapTag(rows[0]) : null;
  }

  async findByAlias(aliasNormalized: string): Promise<CanonicalTag | null> {
    const rows = resultRows(await this.pool.execute(
      `${selectTags} t INNER JOIN tag_aliases a ON a.tag_key = t.tag_key
       WHERE a.alias_normalized = ? AND t.status = 'active' LIMIT 1`,
      [aliasNormalized]));
    return rows[0] ? mapTag(rows[0]) : null;
  }

  async saveTag(tag: CanonicalTag): Promise<CanonicalTag> {
    try {
      await this.pool.execute(
        `INSERT INTO tags
         (tag_key, title, normalized_title, description, color, status,
          created_by_account_id, merged_into_tag_key, created_at, updated_at)
         VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
         ON DUPLICATE KEY UPDATE title = VALUES(title),
          normalized_title = VALUES(normalized_title), description = VALUES(description),
          color = VALUES(color), status = VALUES(status),
          merged_into_tag_key = VALUES(merged_into_tag_key), updated_at = VALUES(updated_at)`,
        [tag.tagKey, tag.title, tag.normalizedTitle, tag.description, tag.color,
         tag.status, tag.createdByAccountId, tag.mergedIntoTagKey,
         tag.createdAt, tag.updatedAt]
      );
      return { ...tag };
    } catch (error) {
      if (errorCode(error) === 'ER_DUP_ENTRY') {
        throw new TagDomainError('tag_title_conflict', 'active tag title already exists', 409);
      }
      throw error;
    }
  }

  async disableTag(tagKey: string, _actorId: string, at: string): Promise<CanonicalTag> {
    const [result] = await this.pool.execute(
      `UPDATE tags SET status = 'disabled', updated_at = ?
       WHERE tag_key = ? AND status = 'active'`, [at, tagKey.trim()]);
    if (Number((result as { affectedRows?: unknown }).affectedRows ?? 0) !== 1) {
      throw new TagDomainError('tag_not_found', 'active tag not found', 404);
    }
    return (await this.findTag(tagKey))!;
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
    const connection = await this.pool.getConnection();
    try {
      await connection.beginTransaction();
      const rows = resultRows(await connection.execute(
        `${selectTags} WHERE tag_key IN (?, ?) FOR UPDATE`, [sourceKey, targetKey]))
        .map(mapTag);
      const source = rows.find((row) => row.tagKey === sourceKey);
      const target = rows.find((row) => row.tagKey === targetKey);
      if (!source || !target || source.status !== 'active' || target.status !== 'active') {
        throw new TagDomainError('tag_not_found', 'active source and target tags are required', 404);
      }
      await this.mergeWithinTransaction(connection, source, target, actorId, at, true);
      await connection.commit();
      return { ...source, status: 'merged', mergedIntoTagKey: targetKey, updatedAt: at };
    } catch (error) {
      await connection.rollback();
      throw error;
    } finally {
      connection.release();
    }
  }

  async aliasesFor(tagKey: string): Promise<TagAlias[]> {
    return resultRows(await this.pool.execute(
      `SELECT alias_normalized, tag_key, display_title, created_by_account_id,
       created_at FROM tag_aliases WHERE tag_key = ? ORDER BY alias_normalized`,
      [tagKey.trim()])).map(mapAlias);
  }

  async assignmentsForSong(musicId: string): Promise<SongTagAssignment[]> {
    return resultRows(await this.pool.execute(
      `${selectAssignments} WHERE music_id = ?
       ORDER BY prominence, weight DESC, tag_key`, [musicId.trim()])).map(mapAssignment);
  }

  async assignmentsForTag(
    tagKey: string,
    limit: number,
    offset: number
  ): Promise<SongTagAssignment[]> {
    return resultRows(await this.pool.execute(
      `${selectAssignments} WHERE tag_key = ?
       ORDER BY weight DESC, music_id LIMIT ? OFFSET ?`,
      [tagKey.trim(), mysqlLimit(limit), mysqlLimit(offset)])).map(mapAssignment);
  }

  async setAssignment(input: SongTagAssignment): Promise<SongTagAssignment> {
    const connection = await this.pool.getConnection();
    const lockName = `qtmusic-tag-${stableId(input.musicId)}`;
    let transactionStarted = false;
    let lockAcquired = false;
    try {
      const lockRows = resultRows(await connection.execute(
        'SELECT GET_LOCK(?, 5) AS acquired', [lockName]));
      lockAcquired = Number(lockRows[0]?.acquired ?? 0) === 1;
      if (!lockAcquired) {
        throw new TagDomainError('tag_assignment_busy', 'tag assignment is busy', 409);
      }
      await connection.beginTransaction();
      transactionStarted = true;
      const tags = resultRows(await connection.execute(
        `${selectTags} WHERE tag_key = ? AND status = 'active' FOR UPDATE`,
        [input.tagKey]));
      if (!tags[0]) throw new TagDomainError('tag_not_found', 'active tag not found', 404);
      const assignments = resultRows(await connection.execute(
        `${selectAssignments} WHERE music_id = ? FOR UPDATE`, [input.musicId]));
      const primaryCount = assignments.filter((row) =>
        String(row.tag_key) !== input.tagKey && row.prominence === 'primary').length;
      if (input.prominence === 'primary' && primaryCount >= MAX_PRIMARY_TAGS) {
        throw new TagDomainError(
          'too_many_primary_tags',
          `a song may have at most ${MAX_PRIMARY_TAGS} primary tags`,
          409
        );
      }
      await connection.execute(
        `INSERT INTO song_tags
         (music_id, tag_key, prominence, weight, source, created_at, updated_at)
         VALUES (?, ?, ?, ?, ?, ?, ?)
         ON DUPLICATE KEY UPDATE prominence = VALUES(prominence),
          weight = VALUES(weight), source = VALUES(source), updated_at = VALUES(updated_at)`,
        [input.musicId, input.tagKey, input.prominence, input.weight, input.source,
         input.createdAt, input.updatedAt]
      );
      await connection.commit();
      transactionStarted = false;
      return { ...input };
    } catch (error) {
      if (transactionStarted) await connection.rollback();
      throw error;
    } finally {
      if (lockAcquired) await connection.execute('SELECT RELEASE_LOCK(?) AS released', [lockName]);
      connection.release();
    }
  }

  async removeAssignment(musicId: string, tagKey: string): Promise<void> {
    await this.pool.execute(
      'DELETE FROM song_tags WHERE music_id = ? AND tag_key = ?',
      [musicId.trim(), tagKey.trim()]
    );
  }

  private async mergeWithinTransaction(
    connection: TagSqlConnection,
    source: CanonicalTag,
    target: CanonicalTag,
    actorId: string,
    at: string,
    createAlias: boolean
  ): Promise<void> {
    await connection.execute(
      `INSERT INTO song_tags
       (music_id, tag_key, prominence, weight, source, created_at, updated_at)
       SELECT music_id, ?, prominence, weight, source, created_at, ?
       FROM song_tags WHERE tag_key = ?
       ON DUPLICATE KEY UPDATE
        prominence = IF(song_tags.prominence = 'primary'
          OR VALUES(prominence) = 'primary', 'primary', 'secondary'),
        weight = GREATEST(song_tags.weight, VALUES(weight)), updated_at = VALUES(updated_at)`,
      [target.tagKey, at, source.tagKey]
    );
    await connection.execute('DELETE FROM song_tags WHERE tag_key = ?', [source.tagKey]);
    await connection.execute(
      'UPDATE tag_aliases SET tag_key = ? WHERE tag_key = ?',
      [target.tagKey, source.tagKey]
    );
    if (createAlias && source.normalizedTitle !== target.normalizedTitle) {
      await connection.execute(
        `INSERT INTO tag_aliases
         (alias_normalized, tag_key, display_title, created_by_account_id, created_at)
         VALUES (?, ?, ?, ?, ?)
         ON DUPLICATE KEY UPDATE tag_key = VALUES(tag_key),
          display_title = VALUES(display_title)`,
        [source.normalizedTitle, target.tagKey, source.title, actorId, at]
      );
    }
    await connection.execute(
      `UPDATE tags SET status = 'merged', merged_into_tag_key = ?, updated_at = ?
       WHERE tag_key = ?`, [target.tagKey, at, source.tagKey]
    );
  }
}
