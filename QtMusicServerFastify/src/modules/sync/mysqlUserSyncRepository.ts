import type { RowDataPacket } from 'mysql2/promise';
import type { AccountSqlPool } from '../accounts/accountRepository.js';
import type { UserSyncRepository } from './userSyncRepository.js';
import type {
  MutationResult,
  SyncBootstrap,
  SyncPage,
  UserChange,
  UserMutation
} from './syncTypes.js';
import { mysqlLimit } from '../../storage/mysql/mysqlPagination.js';

const TOMBSTONE_RETENTION_MS = 30 * 24 * 60 * 60 * 1000;

type RevisionRow = RowDataPacket & { current_revision: number | string };
type ReceiptRow = RowDataPacket & { revision: number | string };
type FavoriteRow = RowDataPacket & {
  entity_id: string;
  liked: number | boolean;
  revision: number | string;
};
type PlaylistRow = RowDataPacket & {
  playlist_id: string; title: string; cover_url: string; description: string;
  revision: number | string;
};
type PlaylistItemRow = RowDataPacket & {
  item_id: string; playlist_id: string; media_id: string; position_value: number | string;
  revision: number | string;
};
type HistoryRow = RowDataPacket & {
  history_id: string; media_id: string; played_at_ms: number | string;
  position_ms: number | string; revision: number | string;
};
type InboxStateRow = RowDataPacket & {
  message_id: string; read_at_ms: number | string | null;
  archived_at_ms: number | string | null; deleted_at_ms: number | string | null;
  revision: number | string;
};
type ChangeRow = RowDataPacket & {
  revision: number | string;
  mutation_id: string;
  entity: UserMutation['entity'];
  operation_name: 'set';
  entity_id: string;
  base_revision: number | string;
  payload: string | Record<string, unknown>;
  changed_at_ms: number | string;
};

function mapChange(row: ChangeRow): UserChange {
  const payload = typeof row.payload === 'string' ? JSON.parse(row.payload) : row.payload;
  return {
    revision: Number(row.revision),
    mutationId: row.mutation_id,
    entity: row.entity,
    operation: row.operation_name,
    entityId: row.entity_id,
    baseRevision: Number(row.base_revision),
    payload,
    changedAtMs: Number(row.changed_at_ms)
  };
}

export class MySqlUserSyncRepository implements UserSyncRepository {
  constructor(private readonly pool: AccountSqlPool) {}

  async bootstrap(userId: string, nowMs: number): Promise<SyncBootstrap> {
    await this.pool.execute(
      `DELETE FROM user_sync_favorites
       WHERE user_id = ? AND liked = 0 AND tombstone_expires_at_ms <= ?`,
      [userId, nowMs]
    );
    const [revisions] = await this.pool.execute<RevisionRow[]>(
      'SELECT current_revision FROM user_sync_revisions WHERE user_id = ?', [userId]
    );
    const [favorites] = await this.pool.execute<FavoriteRow[]>(
      `SELECT entity_id, liked, revision FROM user_sync_favorites
       WHERE user_id = ? AND liked = 1 ORDER BY entity_id`, [userId]
    );
    const [playlists] = await this.pool.execute<PlaylistRow[]>(
      `SELECT playlist_id, title, cover_url, description, revision
       FROM user_sync_playlists WHERE user_id = ? AND deleted = 0 ORDER BY playlist_id`,
      [userId]
    );
    const [playlistItems] = await this.pool.execute<PlaylistItemRow[]>(
      `SELECT item_id, playlist_id, media_id, position_value, revision
       FROM user_sync_playlist_items WHERE user_id = ? AND deleted = 0
       ORDER BY playlist_id, position_value, item_id`, [userId]
    );
    const [history] = await this.pool.execute<HistoryRow[]>(
      `SELECT history_id, media_id, played_at_ms, position_ms, revision
       FROM user_play_history WHERE user_id = ? ORDER BY played_at_ms DESC LIMIT 500`,
      [userId]
    );
    const [inboxStates] = await this.pool.execute<InboxStateRow[]>(
      `SELECT message_id, read_at_ms, archived_at_ms, deleted_at_ms, revision
       FROM inbox_user_states WHERE user_id = ? ORDER BY message_id`, [userId]
    );
    return {
      revision: Number(revisions[0]?.current_revision ?? 0),
      favorites: favorites.map((row) => ({
        entityId: row.entity_id,
        liked: Boolean(row.liked),
        revision: Number(row.revision)
      })),
      playlists: playlists.map((row) => ({
        playlistId: row.playlist_id, title: row.title, coverUrl: row.cover_url,
        description: row.description, revision: Number(row.revision)
      })),
      playlistItems: playlistItems.map((row) => ({
        itemId: row.item_id, playlistId: row.playlist_id, mediaId: row.media_id,
        position: Number(row.position_value), revision: Number(row.revision)
      })),
      history: history.map((row) => ({
        historyId: row.history_id, mediaId: row.media_id,
        playedAtMs: Number(row.played_at_ms), positionMs: Number(row.position_ms),
        revision: Number(row.revision)
      })),
      inboxStates: inboxStates.map((row) => ({
        messageId: row.message_id,
        readAtMs: row.read_at_ms == null ? null : Number(row.read_at_ms),
        archivedAtMs: row.archived_at_ms == null ? null : Number(row.archived_at_ms),
        deletedAtMs: row.deleted_at_ms == null ? null : Number(row.deleted_at_ms),
        revision: Number(row.revision)
      }))
    };
  }

  async changes(userId: string, cursor: number, limit: number): Promise<SyncPage> {
    const [revisions] = await this.pool.execute<RevisionRow[]>(
      'SELECT current_revision FROM user_sync_revisions WHERE user_id = ?', [userId]
    );
    const [rows] = await this.pool.execute<ChangeRow[]>(
      `SELECT revision, mutation_id, entity, operation_name, entity_id,
              base_revision, payload, changed_at_ms
       FROM user_change_log WHERE user_id = ? AND revision > ?
       ORDER BY revision LIMIT ?`,
      [userId, cursor, mysqlLimit(limit + 1)]
    );
    const hasMore = rows.length > limit;
    const changes = rows.slice(0, limit).map(mapChange);
    return {
      fromRevision: cursor,
      toRevision: changes.at(-1)?.revision ?? cursor,
      currentRevision: Number(revisions[0]?.current_revision ?? 0),
      hasMore,
      changes
    };
  }

  async applyMutation(
    userId: string,
    mutation: UserMutation,
    nowMs: number
  ): Promise<MutationResult> {
    const connection = await this.pool.getConnection();
    try {
      await connection.beginTransaction();
      await connection.execute(
        `INSERT IGNORE INTO user_sync_revisions (user_id, current_revision)
         VALUES (?, 0)`, [userId]
      );
      const [revisionRows] = await connection.execute<RevisionRow[]>(
        `SELECT current_revision FROM user_sync_revisions
         WHERE user_id = ? FOR UPDATE`, [userId]
      );
      const [receipts] = await connection.execute<ReceiptRow[]>(
        `SELECT revision FROM processed_mutations
         WHERE user_id = ? AND mutation_id = ?`, [userId, mutation.mutationId]
      );
      if (receipts[0]) {
        await connection.commit();
        return {
          mutationId: mutation.mutationId,
          revision: Number(receipts[0].revision),
          duplicate: true
        };
      }

      const revision = Number(revisionRows[0]?.current_revision ?? 0) + 1;
      await connection.execute(
        `UPDATE user_sync_revisions SET current_revision = ? WHERE user_id = ?`,
        [revision, userId]
      );
      if (mutation.entity === 'favorite') {
        const liked = Boolean(mutation.payload.liked);
        await connection.execute(
          `INSERT INTO user_sync_favorites
           (user_id, entity_id, liked, revision, updated_at_ms, tombstone_expires_at_ms)
           VALUES (?, ?, ?, ?, ?, ?)
           ON DUPLICATE KEY UPDATE liked = VALUES(liked), revision = VALUES(revision),
             updated_at_ms = VALUES(updated_at_ms),
             tombstone_expires_at_ms = VALUES(tombstone_expires_at_ms)`,
          [userId, mutation.entityId, liked ? 1 : 0, revision, nowMs,
            liked ? null : nowMs + TOMBSTONE_RETENTION_MS]
        );
      } else if (mutation.entity === 'playlist') {
        await connection.execute(
          `INSERT INTO user_sync_playlists
           (user_id, playlist_id, title, cover_url, description, deleted, revision)
           VALUES (?, ?, ?, ?, ?, ?, ?)
           ON DUPLICATE KEY UPDATE title = VALUES(title), cover_url = VALUES(cover_url),
             description = VALUES(description), deleted = VALUES(deleted),
             revision = VALUES(revision)`,
          [userId, mutation.entityId, String(mutation.payload.title ?? ''),
            String(mutation.payload.coverUrl ?? ''), String(mutation.payload.description ?? ''),
            mutation.payload.deleted ? 1 : 0, revision]
        );
      } else if (mutation.entity === 'playlistItem') {
        await connection.execute(
          `INSERT INTO user_sync_playlist_items
           (user_id, item_id, playlist_id, media_id, position_value, deleted, revision)
           VALUES (?, ?, ?, ?, ?, ?, ?)
           ON DUPLICATE KEY UPDATE playlist_id = VALUES(playlist_id),
             media_id = VALUES(media_id), position_value = VALUES(position_value),
             deleted = VALUES(deleted), revision = VALUES(revision)`,
          [userId, mutation.entityId, String(mutation.payload.playlistId),
            String(mutation.payload.mediaId), Number(mutation.payload.position),
            mutation.payload.deleted ? 1 : 0, revision]
        );
      } else if (mutation.entity === 'history') {
        await connection.execute(
          `INSERT INTO user_play_history
           (user_id, history_id, media_id, played_at_ms, position_ms, revision)
           VALUES (?, ?, ?, ?, ?, ?)
           ON DUPLICATE KEY UPDATE media_id = VALUES(media_id),
             played_at_ms = VALUES(played_at_ms), position_ms = VALUES(position_ms),
             revision = VALUES(revision)`,
          [userId, mutation.entityId, String(mutation.payload.mediaId),
            Number(mutation.payload.playedAtMs), Number(mutation.payload.positionMs ?? 0), revision]
        );
        await connection.execute(
          `DELETE FROM user_play_history WHERE user_id = ? AND history_id NOT IN
           (SELECT history_id FROM (SELECT history_id FROM user_play_history
             WHERE user_id = ? ORDER BY played_at_ms DESC LIMIT 500) retained)`,
          [userId, userId]
        );
      } else {
        const readAtMs = mutation.payload.readAtMs == null
          ? null : Number(mutation.payload.readAtMs);
        const archivedAtMs = mutation.payload.archivedAtMs == null
          ? null : Number(mutation.payload.archivedAtMs);
        const deletedAtMs = mutation.payload.deletedAtMs == null
          ? null : Number(mutation.payload.deletedAtMs);
        await connection.execute(
          `INSERT INTO inbox_user_states
           (user_id, message_id, read_at_ms, archived_at_ms, deleted_at_ms, revision)
           VALUES (?, ?, ?, ?, ?, ?)
           ON DUPLICATE KEY UPDATE read_at_ms = VALUES(read_at_ms),
             archived_at_ms = VALUES(archived_at_ms), deleted_at_ms = VALUES(deleted_at_ms),
             revision = VALUES(revision)`,
          [userId, mutation.entityId, readAtMs, archivedAtMs, deletedAtMs, revision]
        );
      }
      await connection.execute(
        `INSERT INTO user_change_log
         (user_id, revision, mutation_id, entity, operation_name, entity_id,
          base_revision, payload, changed_at_ms)
         VALUES (?, ?, ?, ?, 'set', ?, ?, ?, ?)`,
        [userId, revision, mutation.mutationId, mutation.entity, mutation.entityId,
          mutation.baseRevision, JSON.stringify(mutation.payload), nowMs]
      );
      await connection.execute(
        `INSERT INTO processed_mutations
         (user_id, mutation_id, revision, created_at_ms) VALUES (?, ?, ?, ?)`,
        [userId, mutation.mutationId, revision, nowMs]
      );
      await connection.execute(
        `DELETE FROM user_sync_favorites
         WHERE user_id = ? AND liked = 0 AND tombstone_expires_at_ms <= ?`,
        [userId, nowMs]
      );
      await connection.commit();
      return { mutationId: mutation.mutationId, revision, duplicate: false };
    } catch (error) {
      await connection.rollback();
      throw error;
    } finally {
      connection.release();
    }
  }
}
