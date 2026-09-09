import { createWriteStream } from 'node:fs';
import { mkdir, rename, rm } from 'node:fs/promises';
import { extname, join } from 'node:path';
import { pipeline } from 'node:stream/promises';
import { Transform, type Readable } from 'node:stream';
import type { InboxService } from '../inbox/inboxService.js';
import type { UploadRepository } from './uploadRepository.js';

export type UploadIntakeErrorCode =
  | 'account_required'
  | 'unsupported_format'
  | 'daily_quota'
  | 'size_limit'
  | 'storage_failure';

export class UploadIntakeError extends Error {
  constructor(
    readonly code: UploadIntakeErrorCode,
    message: string,
    readonly httpStatus: number
  ) {
    super(message);
  }
}

export interface UploadIntakePolicy {
  uploadDir: string;
  maxFileBytes: number;
  maxAcceptedPerDay: number;
  allowedExtensions: string[];
}

export interface UploadIntakeInput {
  actor: { userId: string; username: string } | null;
  fileName: string;
  stream: Readable;
}

export interface UploadReceipt {
  uploadId: string;
  size: number;
  status: 'pending_review';
}

interface UploadIntakeDependencies {
  now(): Date;
  nextId(): string;
}

function startOfUtcDay(date: Date): string {
  return new Date(Date.UTC(
    date.getUTCFullYear(), date.getUTCMonth(), date.getUTCDate()
  )).toISOString();
}

export class UploadIntakeService {
  constructor(
    private readonly uploads: UploadRepository,
    private readonly inbox: Pick<InboxService, 'createPrivate'>,
    private readonly policy: UploadIntakePolicy,
    private readonly dependencies: UploadIntakeDependencies
  ) {}

  async accept(input: UploadIntakeInput): Promise<UploadReceipt> {
    if (!input.actor?.userId.trim()) {
      throw new UploadIntakeError(
        'account_required', 'account session required', 403);
    }
    const extension = extname(input.fileName).toLocaleLowerCase('en-US');
    const allowed = this.policy.allowedExtensions.map((item) =>
      item.toLocaleLowerCase('en-US'));
    if (!allowed.includes(extension)) {
      throw new UploadIntakeError(
        'unsupported_format', 'unsupported upload format', 415);
    }
    const now = this.dependencies.now();
    const used = await this.uploads.countAcceptedSince(
      input.actor.userId, startOfUtcDay(now));
    if (used >= this.policy.maxAcceptedPerDay) {
      throw new UploadIntakeError(
        'daily_quota', 'daily upload quota reached', 429);
    }

    await mkdir(this.policy.uploadDir, { recursive: true });
    const uploadId = this.dependencies.nextId();
    const partName = `${uploadId}.part`;
    const storedName = `${uploadId}${extension}`;
    const partPath = join(this.policy.uploadDir, partName);
    const storedPath = join(this.policy.uploadDir, storedName);
    const createdAt = now.toISOString();
    await this.uploads.create({
      uploadId,
      userId: input.actor.userId,
      username: input.actor.username,
      originalName: input.fileName,
      storedName: partName,
      size: 0,
      status: 'receiving',
      createdAt,
      updatedAt: createdAt,
      reviewerUserId: '',
      reviewDetail: '',
      publishedMediaId: ''
    });

    let size = 0;
    const meter = new Transform({
      transform: (chunk: Buffer, _encoding, callback) => {
        size += chunk.length;
        if (size > this.policy.maxFileBytes) {
          callback(new UploadIntakeError(
            'size_limit', 'upload exceeds configured size limit', 413));
          return;
        }
        callback(null, chunk);
      }
    });

    try {
      await pipeline(input.stream, meter, createWriteStream(partPath, { flags: 'wx' }));
      await rename(partPath, storedPath);
      const completedAt = this.dependencies.now().toISOString();
      await this.uploads.completeIntake(
        uploadId, size, storedName, 'pending_review', '', completedAt);
    } catch (error) {
      await rm(partPath, { force: true });
      await rm(storedPath, { force: true });
      const intakeError = error instanceof UploadIntakeError
        ? error
        : new UploadIntakeError('storage_failure', 'upload storage failed', 500);
      const completedAt = this.dependencies.now().toISOString();
      try {
        await this.uploads.completeIntake(
          uploadId, size, partName, 'upload_failed', intakeError.message, completedAt);
        await this.inbox.createPrivate(
          input.actor.userId,
          '上传失败',
          `文件 ${input.fileName} 上传失败：${intakeError.message}`,
          'upload_failed',
          { uploadId, errorCode: intakeError.code }
        );
      } catch {
        // Preserve the original upload error if persistence is also unavailable.
      }
      throw intakeError;
    }
    try {
      await this.inbox.createPrivate(
        input.actor.userId,
        '上传已收到',
        `文件 ${input.fileName} 已收到，正在等待管理员审核。`,
        'upload_received',
        { uploadId }
      );
    } catch {
      // The accepted file remains authoritative. A notification outage must
      // not delete it or encourage the client to upload the same bytes again.
    }
    return { uploadId, size, status: 'pending_review' };
  }
}
