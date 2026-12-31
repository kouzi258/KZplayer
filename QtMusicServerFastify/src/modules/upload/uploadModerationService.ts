import { createReadStream } from 'node:fs';
import { access, copyFile, mkdir, rename, rm } from 'node:fs/promises';
import { basename, dirname, extname, join, relative, resolve, sep } from 'node:path';
import { catalogContentHash, catalogContentType, catalogMediaId } from '../../catalog/catalogIdentity.js';
import type { MediaCatalog } from '../../catalog/mediaCatalog.js';
import type { InboxService } from '../inbox/inboxService.js';
import type { TagProposalService } from '../tags/tagProposalService.js';
import type { UploadRepository } from './uploadRepository.js';
import type { UploadOperationResult, UploadRecord, UploadState } from './uploadTypes.js';

export type UploadModerationErrorCode =
  | 'not_found'
  | 'invalid_request'
  | 'transition_conflict'
  | 'preview_forbidden';

export class UploadModerationError extends Error {
  constructor(
    readonly code: UploadModerationErrorCode,
    message: string,
    readonly httpStatus: number
  ) {
    super(message);
  }
}

export interface UploadModerationResult {
  uploadId: string;
  operationId: string;
  status: UploadState;
  detail: string;
  publishedMediaId: string;
}

export interface UploadPreviewDescriptor {
  stream: ReturnType<typeof createReadStream>;
  size: number;
  contentType: string;
}

interface ModerationPaths {
  uploadDir: string;
  musicDir: string;
}

interface ModerationDependencies {
  now(): Date;
  nextGrant(): string;
}

interface PreviewGrant {
  uploadId: string;
  expiresAtMs: number;
}

function containedPath(root: string, child: string): string {
  const base = resolve(root);
  const target = resolve(base, child);
  if (target !== base && !target.startsWith(`${base}${sep}`)) {
    throw new UploadModerationError('invalid_request', 'invalid stored file path', 400);
  }
  return target;
}

function safeOriginalName(name: string): string {
  const cleaned = basename(name).replace(/[<>:"/\\|?*\u0000-\u001f]/g, '_').trim();
  const extension = extname(cleaned);
  const stem = cleaned.slice(0, Math.max(0, cleaned.length - extension.length)) || 'uploaded-audio';
  return `${stem.slice(0, Math.max(1, 180 - extension.length))}${extension}`;
}

async function pathExists(path: string): Promise<boolean> {
  try { await access(path); return true; } catch { return false; }
}

async function moveFile(source: string, target: string): Promise<void> {
  try {
    await rename(source, target);
  } catch (error) {
    if ((error as NodeJS.ErrnoException).code !== 'EXDEV') throw error;
    await copyFile(source, target);
    await rm(source);
  }
}

export class UploadModerationService {
  private readonly grants = new Map<string, PreviewGrant>();

  constructor(
    private readonly uploads: UploadRepository,
    private readonly catalog: MediaCatalog,
    private readonly inbox: Pick<InboxService, 'createPrivateOnce'>,
    private readonly paths: ModerationPaths,
    private readonly dependencies: ModerationDependencies,
    private readonly tagProposals?: Pick<TagProposalService, 'publishUpload' | 'summaryForUpload'>
  ) {}

  pendingCount() { return this.uploads.pendingCount(); }

  list(limit: number, offset: number): Promise<UploadRecord[]> {
    return this.uploads.listPending(Math.min(Math.max(limit, 1), 200), Math.max(offset, 0));
  }

  async createPreviewGrant(uploadId: string): Promise<{ grant: string; expiresAt: string }> {
    const upload = await this.requireReviewable(uploadId);
    const grant = this.dependencies.nextGrant();
    const expiresAtMs = this.dependencies.now().getTime() + 5 * 60_000;
    this.pruneGrants();
    this.grants.set(grant, { uploadId: upload.uploadId, expiresAtMs });
    return { grant, expiresAt: new Date(expiresAtMs).toISOString() };
  }

  async openPreview(uploadId: string, grant: string): Promise<UploadPreviewDescriptor> {
    const entry = this.grants.get(grant);
    if (!entry || entry.uploadId !== uploadId || entry.expiresAtMs <= this.dependencies.now().getTime()) {
      this.grants.delete(grant);
      throw new UploadModerationError('preview_forbidden', 'preview grant is invalid or expired', 403);
    }
    const upload = await this.requireReviewable(uploadId);
    const path = this.quarantinePath(upload);
    if (!await pathExists(path)) {
      throw new UploadModerationError('not_found', 'quarantine file not found', 404);
    }
    return {
      stream: createReadStream(path),
      size: upload.size,
      contentType: catalogContentType(upload.originalName) ?? 'application/octet-stream'
    };
  }

  async approve(
    uploadId: string,
    operationId: string,
    reviewerUserId: string,
    retry = false
  ): Promise<UploadModerationResult> {
    this.requireOperationId(operationId);
    const previous = await this.previousResult(uploadId, operationId);
    if (previous) return previous;
    const upload = await this.requireUpload(uploadId);
    const from: UploadState = retry ? 'publishing_failed' : 'pending_review';
    if (!await this.uploads.reserveTransition(upload.uploadId, operationId, from, 'publishing')) {
      const raced = await this.previousResult(uploadId, operationId);
      if (raced) return raced;
      throw new UploadModerationError('transition_conflict', 'upload is already being reviewed', 409);
    }

    const source = this.quarantinePath(upload);
    let target = '';
    let moved = false;
    let targetPreexisted = false;
    let approvedResult: UploadModerationResult;
    try {
      const hash = await catalogContentHash(source);
      const relativePath = join('approved', hash, safeOriginalName(upload.originalName));
      target = containedPath(this.paths.musicDir, relativePath);
      await mkdir(dirname(target), { recursive: true });
      if (await pathExists(target)) {
        targetPreexisted = true;
        if (await catalogContentHash(target) !== hash) throw new Error('published path collision');
        await rm(source, { force: true });
      } else {
        await moveFile(source, target);
      }
      moved = true;
      await this.catalog.reconcile();
      const normalizedRelative = relative(this.paths.musicDir, target).split(sep).join('/');
      const mediaId = catalogMediaId(normalizedRelative);
      const track = await this.catalog.findById(mediaId);
      if (!track?.available || track.contentHash !== hash) {
        throw new Error('published media was not indexed');
      }
      await this.tagProposals?.publishUpload(upload.uploadId, mediaId, reviewerUserId);
      const completedAt = this.dependencies.now().toISOString();
      await this.uploads.completeTransition(
        upload.uploadId, operationId, 'approved', 'published', completedAt,
        reviewerUserId, mediaId);
      approvedResult = this.result(upload, operationId, 'approved', 'published', mediaId);
    } catch (error) {
      if (moved && target && !await pathExists(source) && await pathExists(target)) {
        try {
          if (targetPreexisted) await copyFile(target, source);
          else await moveFile(target, source);
        } catch { /* retained for administrator recovery */ }
      }
      try { await this.catalog.reconcile(); } catch { /* preserve the original publication error */ }
      return this.completeFailure(upload, operationId, 'publishing_failed', error, reviewerUserId);
    }
    await this.notifyResult(upload, approvedResult);
    return approvedResult;
  }

  async reject(
    uploadId: string,
    operationId: string,
    reviewerUserId: string,
    reason: string,
    retry = false
  ): Promise<UploadModerationResult> {
    this.requireOperationId(operationId);
    const normalizedReason = reason.trim();
    if (!normalizedReason) {
      throw new UploadModerationError('invalid_request', 'rejection reason is required', 400);
    }
    const previous = await this.previousResult(uploadId, operationId);
    if (previous) return previous;
    const upload = await this.requireUpload(uploadId);
    const from: UploadState = retry ? 'rejecting_failed' : 'pending_review';
    if (!await this.uploads.reserveTransition(upload.uploadId, operationId, from, 'rejecting')) {
      const raced = await this.previousResult(uploadId, operationId);
      if (raced) return raced;
      throw new UploadModerationError('transition_conflict', 'upload is already being reviewed', 409);
    }
    let rejectedResult: UploadModerationResult;
    try {
      await rm(this.quarantinePath(upload), { force: true });
      const completedAt = this.dependencies.now().toISOString();
      await this.uploads.completeTransition(
        upload.uploadId, operationId, 'rejected', normalizedReason, completedAt,
        reviewerUserId);
      rejectedResult = this.result(upload, operationId, 'rejected', normalizedReason, '');
    } catch (error) {
      return this.completeFailure(upload, operationId, 'rejecting_failed', error, reviewerUserId);
    }
    await this.notifyResult(upload, rejectedResult);
    return rejectedResult;
  }

  async retry(
    uploadId: string,
    operationId: string,
    reviewerUserId: string,
    reason = ''
  ): Promise<UploadModerationResult> {
    const upload = await this.requireUpload(uploadId);
    if (upload.status === 'publishing_failed') {
      return this.approve(uploadId, operationId, reviewerUserId, true);
    }
    if (upload.status === 'rejecting_failed') {
      return this.reject(uploadId, operationId, reviewerUserId, reason, true);
    }
    throw new UploadModerationError('transition_conflict', 'upload is not retryable', 409);
  }

  private async completeFailure(
    upload: UploadRecord,
    operationId: string,
    state: 'publishing_failed' | 'rejecting_failed',
    error: unknown,
    reviewerUserId: string
  ): Promise<UploadModerationResult> {
    const detail = error instanceof Error ? error.message : String(error);
    const completedAt = this.dependencies.now().toISOString();
    await this.uploads.completeTransition(
      upload.uploadId, operationId, state, detail, completedAt, reviewerUserId);
    const result = this.result(upload, operationId, state, detail, '');
    await this.notifyResult(upload, result);
    return result;
  }

  private async previousResult(
    uploadId: string,
    operationId: string
  ): Promise<UploadModerationResult | null> {
    const previous = await this.uploads.operationResult(operationId);
    if (!previous) return null;
    if (previous.uploadId !== uploadId) {
      throw new UploadModerationError('transition_conflict',
        'operation id belongs to another upload', 409);
    }
    const upload = await this.requireUpload(uploadId);
    const result = this.fromOperation(upload, previous);
    await this.notifyResult(upload, result);
    return result;
  }

  private async notifyResult(upload: UploadRecord, result: UploadModerationResult): Promise<void> {
    const approved = result.status === 'approved';
    const rejected = result.status === 'rejected';
    const category = approved ? 'upload_approved' : rejected ? 'upload_rejected' : 'upload_failed';
    const subject = approved ? '上传已通过' : rejected ? '上传未通过' : '上传处理失败';
    const summary = await this.tagProposals?.summaryForUpload(upload.uploadId);
    const tagDetail = summary ? ` 标签：通过 ${summary.counts.accepted}，合并 ${summary.counts.merged}，拒绝 ${summary.counts.rejected}，待审 ${summary.counts.pending}。` : '';
    const body = (approved
      ? `文件 ${upload.originalName} 已通过审核并发布。`
      : rejected
        ? `文件 ${upload.originalName} 未通过审核：${result.detail}`
        : `文件 ${upload.originalName} 处理失败：${result.detail}`) + tagDetail;
    await this.inbox.createPrivateOnce(
      upload.userId, subject, body, category, result.operationId,
      {
        uploadId: upload.uploadId,
        operationId: result.operationId,
        status: result.status,
        ...(summary ? { tagProposals: summary } : {})
      }
    );
  }

  private async requireReviewable(uploadId: string): Promise<UploadRecord> {
    const upload = await this.requireUpload(uploadId);
    if (!['pending_review', 'publishing_failed', 'rejecting_failed'].includes(upload.status)) {
      throw new UploadModerationError('transition_conflict', 'upload is not reviewable', 409);
    }
    return upload;
  }

  private async requireUpload(uploadId: string): Promise<UploadRecord> {
    const upload = await this.uploads.findById(uploadId.trim());
    if (!upload) throw new UploadModerationError('not_found', 'upload not found', 404);
    return upload;
  }

  private quarantinePath(upload: UploadRecord): string {
    return containedPath(this.paths.uploadDir, upload.storedName);
  }

  private requireOperationId(operationId: string): void {
    if (!operationId.trim()) {
      throw new UploadModerationError('invalid_request', 'operationId is required', 400);
    }
  }

  private result(
    upload: UploadRecord,
    operationId: string,
    status: UploadState,
    detail: string,
    publishedMediaId: string
  ): UploadModerationResult {
    return { uploadId: upload.uploadId, operationId, status, detail, publishedMediaId };
  }

  private fromOperation(upload: UploadRecord, operation: UploadOperationResult): UploadModerationResult {
    return this.result(upload, operation.operationId, operation.state, operation.detail,
      upload.publishedMediaId);
  }

  private pruneGrants(): void {
    const now = this.dependencies.now().getTime();
    for (const [grant, entry] of this.grants) {
      if (entry.expiresAtMs <= now) this.grants.delete(grant);
    }
  }
}
