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

const TOMBSTONE_RETENTION_MS = 30 * 24 * 60 * 60 * 1000;

type RevisionRow = RowDataPacket & { current_revision: number | string };
type ReceiptRow = RowDataPacket & { revision: number | string };
type FavoriteRow = RowDataPacket & {
  entity_id: string;
  liked: number | boolean;
  revision: number | string;
};
type ChangeRow = RowDataPacket & {
  revision: number | string;
  mutation_id: string;
  entity: 'favorite';
  operation_name: 'set';
  entity_id: string;
  base_revision: number | string;
  payload: string | { liked: boolean };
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
    payload: { liked: Boolean(payload.liked) },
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
    return {
      revision: Number(revisions[0]?.current_revision ?? 0),
      favorites: favorites.map((row) => ({
        entityId: row.entity_id,
        liked: Boolean(row.liked),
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
      [userId, cursor, limit + 1]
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

  async applyFavorite(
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
      await connection.execute(
        `INSERT INTO user_sync_favorites
         (user_id, entity_id, liked, revision, updated_at_ms, tombstone_expires_at_ms)
         VALUES (?, ?, ?, ?, ?, ?)
         ON DUPLICATE KEY UPDATE liked = VALUES(liked), revision = VALUES(revision),
           updated_at_ms = VALUES(updated_at_ms),
           tombstone_expires_at_ms = VALUES(tombstone_expires_at_ms)`,
        [userId, mutation.entityId, mutation.payload.liked ? 1 : 0, revision, nowMs,
          mutation.payload.liked ? null : nowMs + TOMBSTONE_RETENTION_MS]
      );
      await connection.execute(
        `INSERT INTO user_change_log
         (user_id, revision, mutation_id, entity, operation_name, entity_id,
          base_revision, payload, changed_at_ms)
         VALUES (?, ?, ?, 'favorite', 'set', ?, ?, ?, ?)`,
        [userId, revision, mutation.mutationId, mutation.entityId,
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

