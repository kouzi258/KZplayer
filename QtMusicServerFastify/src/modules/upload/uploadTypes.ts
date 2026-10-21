export type UploadState =
  | 'receiving'
  | 'pending_review'
  | 'upload_failed'
  | 'publishing'
  | 'approved'
  | 'publishing_failed'
  | 'rejecting'
  | 'rejected'
  | 'rejecting_failed';

export interface UploadRecord {
  uploadId: string;
  userId: string;
  username: string;
  originalName: string;
  storedName: string;
  size: number;
  status: UploadState;
  createdAt: string;
  updatedAt: string;
  reviewerUserId: string;
  reviewDetail: string;
  publishedMediaId: string;
  currentOperationId?: string;
}

export interface UploadOperationResult {
  operationId: string;
  uploadId: string;
  state: UploadState;
  detail: string;
  completedAt: string;
}

export const acceptedUploadStates: readonly UploadState[] = [
  'pending_review',
  'publishing',
  'approved',
  'publishing_failed',
  'rejecting',
  'rejected',
  'rejecting_failed'
];

export function normalizeUploadRecord(record: UploadRecord): UploadRecord {
  const uploadId = record.uploadId.trim();
  const userId = record.userId.trim();
  if (!uploadId) throw new Error('upload id is required');
  if (!userId) throw new Error('upload user id is required');
  if (!record.originalName.trim()) throw new Error('original file name is required');
  if (!record.storedName.trim()) throw new Error('stored file name is required');
  if (!Number.isSafeInteger(record.size) || record.size < 0) {
    throw new Error('upload size must be a non-negative safe integer');
  }
  return {
    ...record,
    uploadId,
    userId,
    username: record.username.trim(),
    originalName: record.originalName.trim(),
    storedName: record.storedName.trim(),
    reviewerUserId: record.reviewerUserId.trim(),
    reviewDetail: record.reviewDetail.trim(),
    publishedMediaId: record.publishedMediaId.trim(),
    currentOperationId: record.currentOperationId?.trim() || undefined
  };
}
