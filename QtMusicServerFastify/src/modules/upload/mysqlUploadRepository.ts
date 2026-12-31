import type { ResultSetHeader, RowDataPacket } from 'mysql2/promise';
import type {
  UploadOperationResult,
  UploadRecord,
  UploadState
} from './uploadTypes.js';
import { normalizeUploadRecord } from './uploadTypes.js';
import { isoFromMysqlDateTime, mysqlDateTime } from '../../storage/mysql/mysqlDateTime.js';
import { mysqlLimit } from '../../storage/mysql/mysqlPagination.js';
import type {
  UploadRepository,
  UploadSqlConnection,
  UploadSqlPool
} from './uploadRepository.js';

type SqlRow = RowDataPacket & Record<string, unknown>;

const selectUpload = `SELECT upload_id, user_id, username, original_name,
  stored_name, size, status, created_at, updated_at, reviewer_user_id,
  review_detail, published_media_id, current_operation_id FROM uploads`;

function mapUpload(row: SqlRow): UploadRecord {
  return normalizeUploadRecord({
    uploadId: String(row.uploadId ?? row.upload_id),
    userId: String(row.userId ?? row.user_id),
    username: String(row.username ?? ''),
    originalName: String(row.originalName ?? row.original_name),
    storedName: String(row.storedName ?? row.stored_name),
    size: Number(row.size ?? 0),
    status: String(row.status) as UploadState,
    createdAt: isoFromMysqlDateTime(String(row.createdAt ?? row.created_at)),
    updatedAt: isoFromMysqlDateTime(String(
      row.updatedAt ?? row.updated_at ?? row.createdAt ?? row.created_at)),
    reviewerUserId: String(row.reviewerUserId ?? row.reviewer_user_id ?? ''),
    reviewDetail: String(row.reviewDetail ?? row.review_detail ?? ''),
    publishedMediaId: String(row.publishedMediaId ?? row.published_media_id ?? ''),
    currentOperationId: String(row.currentOperationId ?? row.current_operation_id ?? '') || undefined
  });
}

function affectedRows(result: unknown): number {
  return Number((result as ResultSetHeader).affectedRows ?? 0);
}

export class MySqlUploadRepository implements UploadRepository {
  constructor(private readonly pool: UploadSqlPool) {}

  async create(record: UploadRecord): Promise<UploadRecord> {
    return this.insert(this.pool, record);
  }

  async reserveIntake(record: UploadRecord, sinceIso: string, limit: number): Promise<boolean> {
    const connection = await this.pool.getConnection();
    try {
      await connection.beginTransaction();
      // Serialize the reservation only. The file streams outside the transaction.
      const [owners] = await connection.execute(
        'SELECT user_id FROM users WHERE user_id = ? FOR UPDATE', [record.userId]);
      if (!(owners as SqlRow[]).length) throw new Error('upload account no longer exists');
      const [rows] = await connection.execute(
        `SELECT COUNT(*) AS count FROM uploads WHERE user_id = ?
         AND created_at >= ? AND status <> 'upload_failed'`,
        [record.userId, mysqlDateTime(sinceIso)]);
      const allowed = Number((rows as SqlRow[])[0].count) < limit;
      if (allowed) await this.insert(connection, record);
      await connection.commit();
      return allowed;
    } catch (error) {
      await connection.rollback();
      throw error;
    } finally {
      connection.release();
    }
  }

  private async insert(db: Pick<UploadSqlConnection, 'execute'>, record: UploadRecord): Promise<UploadRecord> {
    const row = normalizeUploadRecord(record);
    await db.execute(
      `INSERT INTO uploads
       (upload_id, user_id, username, original_name, stored_name, size, status,
        created_at, updated_at, reviewer_user_id, review_detail,
        published_media_id, current_operation_id)
       VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, NULL)`,
      [row.uploadId, row.userId, row.username, row.originalName, row.storedName,
       row.size, row.status, mysqlDateTime(row.createdAt),
       mysqlDateTime(row.updatedAt), row.reviewerUserId,
       row.reviewDetail, row.publishedMediaId]
    );
    return row;
  }

  async findById(uploadId: string): Promise<UploadRecord | null> {
    const [rows] = await this.pool.execute(
      `${selectUpload} WHERE upload_id = ? LIMIT 1`, [uploadId.trim()]);
    const row = (rows as SqlRow[])[0];
    return row ? mapUpload(row) : null;
  }

  async pendingCount(): Promise<number> {
    const [rows]=await this.pool.execute(
      "SELECT COUNT(*) count FROM uploads WHERE status IN ('pending_review','publishing_failed','rejecting_failed')");
    return Number((rows as SqlRow[])[0].count);
  }

  async listPending(limit: number, offset: number): Promise<UploadRecord[]> {
    const [rows] = await this.pool.execute(
      `${selectUpload} WHERE status IN ('pending_review', 'publishing_failed', 'rejecting_failed')
       ORDER BY created_at, upload_id LIMIT ? OFFSET ?`,
      [mysqlLimit(limit), mysqlLimit(offset)]
    );
    return (rows as SqlRow[]).map(mapUpload);
  }

  async countAcceptedSince(userId: string, sinceIso: string): Promise<number> {
    const [rows] = await this.pool.execute(
      `SELECT COUNT(*) AS count FROM uploads
       WHERE user_id = ? AND created_at >= ?
       AND status NOT IN ('receiving', 'upload_failed')`,
      [userId.trim(), mysqlDateTime(sinceIso)]
    );
    return Number((rows as SqlRow[])[0]?.count ?? 0);
  }

  async completeIntake(
    uploadId: string,
    size: number,
    storedName: string,
    state: 'pending_review' | 'upload_failed',
    detail: string,
    completedAt: string
  ): Promise<void> {
    const [result] = await this.pool.execute(
      `UPDATE uploads SET size = ?, stored_name = ?, status = ?,
       review_detail = ?, updated_at = ?
       WHERE upload_id = ? AND status = 'receiving'`,
      [size, storedName, state, detail, mysqlDateTime(completedAt), uploadId.trim()]
    );
    if (affectedRows(result) !== 1) throw new Error('upload intake is not active');
  }

  async reserveTransition(
    uploadId: string,
    operationId: string,
    from: UploadState,
    to: UploadState
  ): Promise<boolean> {
    const [result] = await this.pool.execute(
      `UPDATE uploads SET status = ?, updated_at = ?, current_operation_id = ?
       WHERE upload_id = ? AND status = ?`,
      [to, mysqlDateTime(new Date()), operationId.trim(), uploadId.trim(), from]
    );
    return affectedRows(result) === 1;
  }

  async completeTransition(
    uploadId: string,
    operationId: string,
    state: UploadState,
    detail: string,
    completedAt: string,
    reviewerUserId: string,
    publishedMediaId = ''
  ): Promise<void> {
    const connection = await this.pool.getConnection();
    try {
      await connection.beginTransaction();
      await connection.execute(
        `INSERT INTO upload_operations
         (operation_id, upload_id, state, detail, completed_at)
         VALUES (?, ?, ?, ?, ?)`,
        [operationId.trim(), uploadId.trim(), state, detail, mysqlDateTime(completedAt)]
      );
      const [result] = await connection.execute(
        `UPDATE uploads SET status = ?, review_detail = ?, updated_at = ?,
         reviewer_user_id = ?, published_media_id = ?
         WHERE upload_id = ? AND current_operation_id = ?`,
        [state, detail, mysqlDateTime(completedAt), reviewerUserId.trim(),
         publishedMediaId.trim(), uploadId.trim(), operationId.trim()]
      );
      if (affectedRows(result) !== 1) {
        throw new Error('upload transition is not reserved by this operation');
      }
      await connection.commit();
    } catch (error) {
      await connection.rollback();
      throw error;
    } finally {
      connection.release();
    }
  }

  async operationResult(operationId: string): Promise<UploadOperationResult | null> {
    const [rows] = await this.pool.execute(
      `SELECT operation_id AS operationId, upload_id AS uploadId,
       state, detail, completed_at AS completedAt
       FROM upload_operations WHERE operation_id = ? LIMIT 1`,
      [operationId.trim()]
    );
    const row = (rows as SqlRow[])[0];
    return row ? {
      operationId: String(row.operationId ?? row.operation_id),
      uploadId: String(row.uploadId ?? row.upload_id),
      state: String(row.state) as UploadState,
      detail: String(row.detail ?? ''),
      completedAt: isoFromMysqlDateTime(String(row.completedAt ?? row.completed_at))
    } : null;
  }
}
