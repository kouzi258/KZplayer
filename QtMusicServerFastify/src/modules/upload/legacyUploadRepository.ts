import type { Store } from '../../storage/store.js';
import type {
  UploadOperationRecord as StoredOperation,
  UploadRecord as StoredUpload
} from '../../storage/types.js';
import type { UploadOperationResult, UploadRecord, UploadState } from './uploadTypes.js';
import { acceptedUploadStates, normalizeUploadRecord } from './uploadTypes.js';
import type { UploadRepository } from './uploadRepository.js';

function normalizeStoredUpload(row: StoredUpload): UploadRecord {
  return normalizeUploadRecord({
    ...row,
    status: row.status as UploadState,
    updatedAt: row.updatedAt || row.createdAt,
    reviewerUserId: row.reviewerUserId || '',
    reviewDetail: row.reviewDetail || '',
    publishedMediaId: row.publishedMediaId || '',
    currentOperationId: row.currentOperationId || undefined
  });
}

function toResult(row: StoredOperation): UploadOperationResult {
  return {
    operationId: row.operationId,
    uploadId: row.uploadId,
    state: row.state as UploadState,
    detail: row.detail,
    completedAt: row.completedAt
  };
}

export class LegacyUploadRepository implements UploadRepository {
  constructor(private readonly store: Store) {}

  async reserveIntake(record: UploadRecord, sinceIso: string, limit: number): Promise<boolean> {
    const normalized = normalizeUploadRecord(record);
    return this.store.update((data) => {
      const used = data.uploads.filter((item) =>
        item.userId === normalized.userId && item.createdAt >= sinceIso
          && item.status !== 'upload_failed').length;
      if (used >= limit) return false;
      if (data.uploads.some((item) => item.uploadId === normalized.uploadId)) {
        throw new Error('upload id already exists');
      }
      data.uploads.push({ ...normalized });
      return true;
    });
  }

  async create(record: UploadRecord): Promise<UploadRecord> {
    const normalized = normalizeUploadRecord(record);
    return this.store.update((data) => {
      if (data.uploads.some((row) => row.uploadId === normalized.uploadId)) {
        throw new Error('upload id already exists');
      }
      data.uploads.push({ ...normalized });
      return structuredClone(normalized);
    });
  }

  async findById(uploadId: string): Promise<UploadRecord | null> {
    const row = (await this.store.uploads()).find((item) => item.uploadId === uploadId.trim());
    return row ? normalizeStoredUpload(row) : null;
  }

  async pendingCount(): Promise<number> {
    return (await this.store.uploads()).map(normalizeStoredUpload)
      .filter(row=>['pending_review','publishing_failed','rejecting_failed'].includes(row.status)).length;
  }

  async listPending(limit: number, offset: number): Promise<UploadRecord[]> {
    return (await this.store.uploads())
      .map(normalizeStoredUpload)
      .filter((row) => ['pending_review', 'publishing_failed', 'rejecting_failed']
        .includes(row.status))
      .sort((left, right) => left.createdAt.localeCompare(right.createdAt)
        || left.uploadId.localeCompare(right.uploadId))
      .slice(Math.max(0, offset), Math.max(0, offset) + Math.max(0, limit));
  }

  async countAcceptedSince(userId: string, sinceIso: string): Promise<number> {
    return (await this.store.uploads()).filter((row) =>
      row.userId === userId
      && row.createdAt >= sinceIso
      && acceptedUploadStates.includes(row.status as UploadState)
    ).length;
  }

  async completeIntake(
    uploadId: string,
    size: number,
    storedName: string,
    state: 'pending_review' | 'upload_failed',
    detail: string,
    completedAt: string
  ): Promise<void> {
    await this.store.update((data) => {
      const row = data.uploads.find((item) => item.uploadId === uploadId.trim());
      if (!row || row.status !== 'receiving') {
        throw new Error('upload intake is not active');
      }
      row.size = size;
      row.storedName = storedName;
      row.status = state;
      row.reviewDetail = detail;
      row.updatedAt = completedAt;
    });
  }

  async reserveTransition(
    uploadId: string,
    operationId: string,
    from: UploadState,
    to: UploadState
  ): Promise<boolean> {
    return this.store.update((data) => {
      const row = data.uploads.find((item) => item.uploadId === uploadId.trim());
      if (!row || row.status !== from) return false;
      row.status = to;
      row.updatedAt = new Date().toISOString();
      row.currentOperationId = operationId.trim();
      return true;
    });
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
    await this.store.update((data) => {
      const row = data.uploads.find((item) => item.uploadId === uploadId.trim());
      if (!row || row.currentOperationId !== operationId.trim()) {
        throw new Error('upload transition is not reserved by this operation');
      }
      data.uploadOperations ??= [];
      const existing = data.uploadOperations.find((item) =>
        item.operationId === operationId.trim());
      if (existing) return;
      row.status = state;
      row.reviewDetail = detail;
      row.updatedAt = completedAt;
      row.reviewerUserId = reviewerUserId.trim();
      row.publishedMediaId = publishedMediaId.trim();
      data.uploadOperations.push({
        operationId: operationId.trim(),
        uploadId: uploadId.trim(),
        state,
        detail,
        completedAt
      });
    });
  }

  async operationResult(operationId: string): Promise<UploadOperationResult | null> {
    const data = await this.store.read();
    const row = data.uploadOperations?.find((item) =>
      item.operationId === operationId.trim());
    return row ? toResult(row) : null;
  }
}
