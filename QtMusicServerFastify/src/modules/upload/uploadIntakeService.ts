import { createWriteStream } from 'node:fs';
import { createHash } from 'node:crypto';
import { mkdir, rename, rm, open, stat, readdir } from 'node:fs/promises';
import { extname, join } from 'node:path';
import { pipeline } from 'node:stream/promises';
import { Transform, type Readable } from 'node:stream';
import type { InboxService } from '../inbox/inboxService.js';
import type { UploadRepository } from './uploadRepository.js';

// Wire size may change between requests. Recovery always rounds down to
// the original unit so transfers can resume across client upgrades.
const uploadUnit = 1024 * 1024;
export const maxUploadPartBytes = 4 * uploadUnit;

export type UploadIntakeErrorCode =
  | 'account_required'
  | 'unsupported_format'
  | 'daily_quota'
  | 'size_limit'
  | 'invalid_part'
  | 'transfer_expired'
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

  // The transfer id belongs to one account. The committed file length, not the
  // client's progress event, determines where the next part may start.
  private readonly locks = new Map<string, Promise<void>>();

  private transferKey(userId: string, id: string): string {
    if (!/^[a-zA-Z0-9-]{16,64}$/.test(id)) {
      throw new UploadIntakeError('invalid_part', 'invalid transfer id', 400);
    }
    return 'upl_c_' + createHash('sha256').update(JSON.stringify([userId, id])).digest('hex').slice(0, 48);
  }

  private async locked<T>(key: string, operation: () => Promise<T>): Promise<T> {
    const previous = this.locks.get(key);
    let release!: () => void;
    const next = new Promise<void>((resolve) => { release = resolve; });
    this.locks.set(key, next);
    try {
      await previous;
      return await operation();
    } finally {
      release();
      if (this.locks.get(key) === next) this.locks.delete(key);
    }
  }

  async discardPart(userId: string, transferId: string): Promise<void> {
    await this.discardKey(this.transferKey(userId, transferId));
  }

  private async discardKey(key: string, expiredBefore?: number): Promise<void> {
    await this.locked(key, async () => {
      const row = await this.uploads.findById(key);
      if (!row || row.status !== 'receiving') return;
      const path = join(this.policy.uploadDir, key + '.part');
      if (expiredBefore !== undefined && (await stat(path)).mtimeMs > expiredBefore) return;
      await this.uploads.completeIntake(key, 0, key + '.part', 'upload_failed',
        'transfer canceled or expired', this.dependencies.now().toISOString());
      await rm(path, { force: true });
    });
  }

  async expireParts(): Promise<void> {
    const cutoff = this.dependencies.now().getTime() - 24 * 60 * 60 * 1000;
    const files = await readdir(this.policy.uploadDir).catch(() => [] as string[]);
    for (const name of files) {
      if (!/^upl_c_[0-9a-f]{48}\.part$/.test(name)) continue;
      const file = await stat(join(this.policy.uploadDir, name)).catch(() => null);
      if (file && file.mtimeMs < cutoff) {
        await this.discardKey(name.slice(0, -5), cutoff).catch(() => undefined);
      }
    }
  }

  async receivePart(input: UploadIntakeInput, transferId: string, offset: number, total: number,
                    partBytes = uploadUnit) {
    const actor = input.actor;
    if (!actor?.userId.trim()) throw new UploadIntakeError('account_required', 'account required', 403);
    const key = this.transferKey(actor.userId, transferId);
    const extension = extname(input.fileName).toLowerCase();
    if (!this.policy.allowedExtensions.some((e) => e.toLowerCase() === extension)) {
      throw new UploadIntakeError('unsupported_format', 'unsupported upload format', 415);
    }
    if (partBytes !== uploadUnit && partBytes !== maxUploadPartBytes) {
      throw new UploadIntakeError('invalid_part', 'invalid part size', 400);
    }
    if (!Number.isSafeInteger(total) || total <= 0 || total > this.policy.maxFileBytes) {
      throw new UploadIntakeError('size_limit', 'invalid upload size', 413);
    }
    if (!Number.isSafeInteger(offset) || offset < 0 || offset >= total || offset % uploadUnit !== 0) {
      throw new UploadIntakeError('invalid_part', 'invalid upload offset', 400);
    }
    const expected = Math.min(partBytes, total - offset);
    const buffers: Buffer[] = [];
    let length = 0;
    for await (const bytes of input.stream) {
      length += bytes.length;
      if (length > expected) throw new UploadIntakeError('invalid_part', 'oversized part', 413);
      buffers.push(bytes);
    }
    if (length !== expected) throw new UploadIntakeError('invalid_part', 'incomplete part', 400);

    return this.locked(key, async () => {
      const now = this.dependencies.now();
      const part = key + '.part';
      const name = key + extension;
      const path = join(this.policy.uploadDir, part);
      const destination = join(this.policy.uploadDir, name);
      const ack = (received: number) => ({
        upload_id: key, received_bytes: received,
        status: received === total ? 'pending_review' : 'receiving'
      });
      const existing = await this.uploads.findById(key);
      if (existing) {
        if (existing.status === 'upload_failed') {
          throw new UploadIntakeError('transfer_expired', 'transfer expired', 410);
        }
        if (existing.userId !== actor.userId || existing.originalName !== input.fileName
            || existing.size !== total) {
          throw new UploadIntakeError('invalid_part', 'file identity changed', 409);
        }
        if (existing.status !== 'receiving') return ack(total);
      } else {
        if (offset !== 0) return ack(0);
        await mkdir(this.policy.uploadDir, { recursive: true });
        const reserved = await this.uploads.reserveIntake({
          uploadId: key, userId: actor.userId, username: actor.username, originalName: input.fileName,
          storedName: part, size: total, status: 'receiving', createdAt: now.toISOString(),
          updatedAt: now.toISOString(), reviewerUserId: '', reviewDetail: '', publishedMediaId: ''
        }, startOfUtcDay(now), this.policy.maxAcceptedPerDay);
        if (!reserved) throw new UploadIntakeError('daily_quota', 'daily upload quota reached', 429);
      }

      // Recover the window between publishing the file and persisting its receipt.
      const published = existing && (await stat(destination).catch(() => null))?.size === total;
      if (!published) {
        const file = await open(path, 'a+');
        try {
          const onDisk = (await file.stat()).size;
          if (onDisk !== total) {
            const confirmed = Math.floor(onDisk / uploadUnit) * uploadUnit;
            if (confirmed !== onDisk) await file.truncate(confirmed);
            if (offset !== confirmed) return ack(confirmed);
            await file.writeFile(Buffer.concat(buffers));
            await file.sync();
            if (offset + length < total) return ack(offset + length);
          }
        } finally {
          await file.close();
        }
        await rename(path, destination);
      }
      await this.uploads.completeIntake(key, total, name, 'pending_review', '',
        this.dependencies.now().toISOString());
      await this.inbox.createPrivate(actor.userId, '上传已收到',
        `文件 ${input.fileName} 已收到，正在等待管理员审核。`,
        'upload_received', { uploadId: key }).catch(() => undefined);
      return ack(total);
    });
  }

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
    await mkdir(this.policy.uploadDir, { recursive: true });
    const uploadId = this.dependencies.nextId();
    const partName = `${uploadId}.part`;
    const storedName = `${uploadId}${extension}`;
    const partPath = join(this.policy.uploadDir, partName);
    const storedPath = join(this.policy.uploadDir, storedName);
    const createdAt = now.toISOString();
    const reserved = await this.uploads.reserveIntake({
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
    }, startOfUtcDay(now), this.policy.maxAcceptedPerDay);
    if (!reserved) {
      throw new UploadIntakeError(
        'daily_quota', 'daily upload quota reached', 429);
    }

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
