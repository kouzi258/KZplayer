import assert from 'node:assert/strict';
import { mkdtemp, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import test from 'node:test';
import type { RowDataPacket } from 'mysql2/promise';
import { LegacyUploadRepository } from '../src/modules/upload/legacyUploadRepository.js';
import { MySqlUploadRepository } from '../src/modules/upload/mysqlUploadRepository.js';
import type {
  UploadRecord,
  UploadRepository,
  UploadSqlPool
} from '../src/modules/upload/uploadRepository.js';
import { JsonFileStore } from '../src/storage/jsonStore.js';
import { schemaStatements } from '../src/storage/mysql/schema.js';

const pending = (uploadId: string, userId = 'user-1'): UploadRecord => ({
  uploadId,
  userId,
  username: userId === 'user-1' ? 'alice' : 'bob',
  originalName: `${uploadId}.mp3`,
  storedName: `${uploadId}.part`,
  size: 1024,
  status: 'pending_review',
  createdAt: '2026-09-09T00:00:00.000Z',
  updatedAt: '2026-09-09T00:00:00.000Z',
  reviewerUserId: '',
  reviewDetail: '',
  publishedMediaId: ''
});

async function repositoryContract(repository: UploadRepository): Promise<void> {
  assert.equal((await repository.create(pending('upl-1'))).status, 'pending_review');
  await repository.create({
    ...pending('upl-2'),
    createdAt: '2026-09-10T00:00:00.000Z',
    updatedAt: '2026-09-10T00:00:00.000Z'
  });
  await repository.create({ ...pending('upl-3'), status: 'upload_failed' });
  await repository.create(pending('upl-4', 'user-2'));

  assert.equal(await repository.countAcceptedSince(
    'user-1', '2026-09-09T12:00:00.000Z'), 1);
  assert.deepEqual(
    (await repository.listPending(10, 0)).map((row) => row.uploadId),
    ['upl-1', 'upl-4', 'upl-2']
  );

  assert.equal(await repository.reserveTransition(
    'upl-1', 'op-approve', 'pending_review', 'publishing'), true);
  assert.equal(await repository.reserveTransition(
    'upl-1', 'op-reject', 'pending_review', 'rejecting'), false);
  await repository.completeTransition(
    'upl-1', 'op-approve', 'approved', 'published',
    '2026-09-09T01:00:00.000Z', 'admin-1', 'media-1'
  );

  const completed = await repository.findById('upl-1');
  assert.equal(completed?.status, 'approved');
  assert.equal(completed?.reviewerUserId, 'admin-1');
  assert.equal(completed?.publishedMediaId, 'media-1');
  assert.deepEqual(await repository.operationResult('op-approve'), {
    operationId: 'op-approve',
    uploadId: 'upl-1',
    state: 'approved',
    detail: 'published',
    completedAt: '2026-09-09T01:00:00.000Z'
  });
}

test('legacy upload repository satisfies moderation contract', async () => {
  const root = await mkdtemp(join(tmpdir(), 'qtmusic-upload-repository-'));
  try {
    await repositoryContract(new LegacyUploadRepository(
      new JsonFileStore(join(root, 'store.json'))
    ));
  } finally {
    await rm(root, { recursive: true, force: true });
  }
});

type MemoryRow = RowDataPacket & Record<string, unknown>;

class MemoryUploadSqlPool {
  uploads = new Map<string, UploadRecord>();
  operations = new Map<string, {
    operationId: string;
    uploadId: string;
    state: string;
    detail: string;
    completedAt: string;
  }>();

  async execute(sql: string, values: unknown[] = []): Promise<[unknown, unknown]> {
    const normalized = sql.replace(/\s+/g, ' ').trim().toLowerCase();
    if (normalized.startsWith('insert into uploads')) {
      const record = pending(String(values[0]), String(values[1]));
      [record.username, record.originalName, record.storedName] =
        [String(values[2]), String(values[3]), String(values[4])];
      record.size = Number(values[5]);
      record.status = String(values[6]) as UploadRecord['status'];
      record.createdAt = String(values[7]);
      record.updatedAt = String(values[8]);
      this.uploads.set(record.uploadId, record);
      return [{ affectedRows: 1 }, []];
    }
    if (normalized.includes('from uploads where upload_id = ?')) {
      const row = this.uploads.get(String(values[0]));
      return [row ? [this.row(row)] : [], []];
    }
    if (normalized.includes('from uploads where status =')) {
      const rows = [...this.uploads.values()]
        .filter((row) => row.status === 'pending_review')
        .sort((left, right) => left.createdAt.localeCompare(right.createdAt))
        .slice(Number(values[1]), Number(values[1]) + Number(values[0]));
      return [rows.map((row) => this.row(row)), []];
    }
    if (normalized.startsWith('select count(*)') && normalized.includes('from uploads')) {
      const count = [...this.uploads.values()].filter((row) =>
        row.userId === values[0]
        && row.createdAt >= String(values[1])
        && row.status !== 'receiving'
        && row.status !== 'upload_failed').length;
      return [[{ count }], []];
    }
    if (normalized.startsWith('update uploads')
        && normalized.includes('set status = ?, updated_at = ?, current_operation_id = ?')) {
      const row = this.uploads.get(String(values[3]));
      if (!row || row.status !== values[4]) return [{ affectedRows: 0 }, []];
      row.status = String(values[0]) as UploadRecord['status'];
      row.updatedAt = String(values[1]);
      row.currentOperationId = String(values[2]);
      return [{ affectedRows: 1 }, []];
    }
    if (normalized.startsWith('insert into upload_operations')) {
      this.operations.set(String(values[0]), {
        operationId: String(values[0]), uploadId: String(values[1]),
        state: String(values[2]), detail: String(values[3]), completedAt: String(values[4])
      });
      return [{ affectedRows: 1 }, []];
    }
    if (normalized.startsWith('update uploads') && normalized.includes('reviewer_user_id')) {
      const row = this.uploads.get(String(values[5]));
      if (!row || (row as UploadRecord & { currentOperationId?: string }).currentOperationId !== values[6]) {
        return [{ affectedRows: 0 }, []];
      }
      row.status = String(values[0]) as UploadRecord['status'];
      row.reviewDetail = String(values[1]);
      row.updatedAt = String(values[2]);
      row.reviewerUserId = String(values[3]);
      row.publishedMediaId = String(values[4]);
      return [{ affectedRows: 1 }, []];
    }
    if (normalized.includes('from upload_operations where operation_id = ?')) {
      const row = this.operations.get(String(values[0]));
      return [row ? [row] : [], []];
    }
    throw new Error(`Unexpected SQL in upload repository test: ${sql}`);
  }

  async getConnection(): Promise<this> { return this; }
  async beginTransaction(): Promise<void> {}
  async commit(): Promise<void> {}
  async rollback(): Promise<void> {}
  release(): void {}

  private row(record: UploadRecord): MemoryRow {
    return {
      upload_id: record.uploadId, user_id: record.userId,
      username: record.username, original_name: record.originalName,
      stored_name: record.storedName, size: record.size, status: record.status,
      created_at: record.createdAt, updated_at: record.updatedAt,
      reviewer_user_id: record.reviewerUserId, review_detail: record.reviewDetail,
      published_media_id: record.publishedMediaId,
      current_operation_id: (record as UploadRecord & { currentOperationId?: string }).currentOperationId ?? ''
    } as MemoryRow;
  }
}

test('MySQL upload repository satisfies moderation contract', async () => {
  await repositoryContract(new MySqlUploadRepository(
    new MemoryUploadSqlPool() as unknown as UploadSqlPool
  ));
});

test('MySQL schema contains moderation state and idempotency storage', () => {
  const schema = schemaStatements.join('\n');
  assert.match(schema, /current_operation_id/i);
  assert.match(schema, /CREATE TABLE IF NOT EXISTS upload_operations/i);
  assert.match(schema, /UNIQUE KEY uq_upload_operation/i);
});
