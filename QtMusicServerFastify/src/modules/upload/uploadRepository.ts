import type { ExecuteValues } from 'mysql2/promise';
import type { UploadOperationResult, UploadRecord, UploadState } from './uploadTypes.js';

export type { UploadOperationResult, UploadRecord, UploadState } from './uploadTypes.js';

export interface UploadSqlConnection {
  execute(sql: string, values?: ExecuteValues): Promise<[unknown, unknown]>;
  beginTransaction(): Promise<void>;
  commit(): Promise<void>;
  rollback(): Promise<void>;
  release(): void;
}

export interface UploadSqlPool {
  execute(sql: string, values?: ExecuteValues): Promise<[unknown, unknown]>;
  getConnection(): Promise<UploadSqlConnection>;
}

export interface UploadRepository {
  reserveIntake(record: UploadRecord, sinceIso: string, limit: number): Promise<boolean>;
  create(record: UploadRecord): Promise<UploadRecord>;
  findById(uploadId: string): Promise<UploadRecord | null>;
  pendingCount(): Promise<number>;
  listPending(limit: number, offset: number): Promise<UploadRecord[]>;
  countAcceptedSince(userId: string, sinceIso: string): Promise<number>;
  completeIntake(
    uploadId: string,
    size: number,
    storedName: string,
    state: 'pending_review' | 'upload_failed',
    detail: string,
    completedAt: string
  ): Promise<void>;
  reserveTransition(
    uploadId: string,
    operationId: string,
    from: UploadState,
    to: UploadState
  ): Promise<boolean>;
  completeTransition(
    uploadId: string,
    operationId: string,
    state: UploadState,
    detail: string,
    completedAt: string,
    reviewerUserId: string,
    publishedMediaId?: string
  ): Promise<void>;
  operationResult(operationId: string): Promise<UploadOperationResult | null>;
}
