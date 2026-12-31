import { createHash } from 'node:crypto';
import { createReadStream } from 'node:fs';
import { access, mkdir, rename, rm } from 'node:fs/promises';
import { join } from 'node:path';
import type { AppConfig } from '../../core/config.js';
import type { CatalogMediaFileLocator, LocatedMediaFile } from '../media/catalogMediaFileLocator.js';
import type { NormalizedByteRange } from '../media/byteRangeParser.js';
import { representationArtifactKey, representationProfile } from './representationProfiles.js';
import type { RepresentationRepository } from './representationRepository.js';
import { RepresentationJanitor } from './representationJanitor.js';
import type { TranscodeAdapter } from './transcodeAdapter.js';
import type {
  OpenRepresentation,
  RepresentationArtifact,
  RepresentationFallback,
  RepresentationJob,
  RepresentationProfile,
  RepresentationResult
} from './representationTypes.js';

interface QueuedWork { key: string; source: LocatedMediaFile; profile: RepresentationProfile; }

export class MediaRepresentation {
  private readonly queue: QueuedWork[] = [];
  private readonly active = new Set<string>();
  private readonly openArtifacts = new Map<string, number>();
  private readonly janitor: RepresentationJanitor;
  private toolAvailable = false;
  private closing = false;
  private janitorTimer: ReturnType<typeof setInterval> | null = null;

  constructor(
    private readonly locator: CatalogMediaFileLocator,
    private readonly repository: RepresentationRepository,
    private readonly adapter: TranscodeAdapter,
    private readonly config: AppConfig
  ) {
    this.janitor = new RepresentationJanitor(
      repository, config.representations.cacheDir, config.representations.maxBytes,
      config.representations.minFreeBytes, () => this.protectedKeys()
    );
  }

  async initialize(): Promise<void> {
    await mkdir(this.config.representations.cacheDir, { recursive: true });
    this.repository.initialize();
    this.repository.recoverInterrupted(Date.now());
    this.toolAvailable = this.config.representations.enabled && await this.adapter.available();
    await this.removeMissingRows();
    await this.janitor.run();
    this.janitorTimer = setInterval(
      () => void this.janitor.run().catch(() => {
        // Cleanup failure must not interrupt playback or the transcode queue.
      }),
      this.config.representations.cleanupIntervalSeconds * 1000
    );
    this.janitorTimer.unref();
  }

  async close(): Promise<void> {
    this.closing = true;
    if (this.janitorTimer) clearInterval(this.janitorTimer);
    this.janitorTimer = null;
    while (this.active.size > 0) await new Promise((resolve) => setTimeout(resolve, 10));
    this.repository.close();
  }

  async resolve(mediaId: string, profile: RepresentationProfile): Promise<RepresentationResult | null> {
    const source = await this.locator.locate(mediaId);
    if (!source) return null;
    const key = representationArtifactKey(mediaId, source.versionTag, profile);
    const artifact = await this.validArtifact(key);
    const fallback = this.fallback(source);
    if (artifact) {
      this.repository.touchArtifact(key, Date.now());
      return { state: 'ready', requestedProfile: profile, actualProfile: profile, artifact, fallback };
    }
    const job = this.repository.job(key);
    if (!this.config.representations.enabled || !this.toolAvailable) {
      return {
        state: 'unavailable', requestedProfile: profile, actualProfile: source.quality,
        fallback, message: this.config.representations.enabled
          ? 'FFmpeg tools are unavailable' : 'server transcoding is disabled'
      };
    }
    if (job?.state === 'failed' && job.attempts >= this.config.representations.maxAttempts) {
      return {
        state: 'failed', requestedProfile: profile, actualProfile: source.quality,
        fallback, message: job.error
      };
    }
    return {
      state: 'preparing', requestedProfile: profile, actualProfile: source.quality,
      fallback, retryAfterSeconds: 2
    };
  }

  async request(mediaId: string, profile: RepresentationProfile): Promise<RepresentationResult | null> {
    const source = await this.locator.locate(mediaId);
    if (!source) return null;
    const current = await this.resolve(mediaId, profile);
    if (!current || current.state === 'ready' || current.state === 'unavailable') return current;
    const key = representationArtifactKey(mediaId, source.versionTag, profile);
    const old = this.repository.job(key);
    if (!this.active.has(key) && !this.queue.some((item) => item.key === key)
        && (!old || old.state !== 'failed' || old.attempts < this.config.representations.maxAttempts)) {
      const job: RepresentationJob = {
        artifactKey: key, mediaId, sourceVersionTag: source.versionTag, profile,
        state: 'queued', attempts: old?.attempts ?? 0, error: old?.error ?? '', updatedAt: Date.now()
      };
      this.repository.saveJob(job);
      this.queue.push({ key, source, profile });
      this.pump();
    }
    return this.resolve(mediaId, profile);
  }

  async open(
    mediaId: string,
    profile: RepresentationProfile,
    range?: NormalizedByteRange
  ): Promise<OpenRepresentation | null> {
    const source = await this.locator.locate(mediaId);
    if (!source) return null;
    const key = representationArtifactKey(mediaId, source.versionTag, profile);
    const artifact = await this.validArtifact(key);
    if (!artifact) return null;
    this.repository.touchArtifact(key, Date.now());
    const stream = range
      ? createReadStream(artifact.absolutePath, { start: range.start, end: range.end })
      : createReadStream(artifact.absolutePath);
    this.openArtifacts.set(key, (this.openArtifacts.get(key) ?? 0) + 1);
    let released = false;
    const release = () => {
      if (released) return;
      released = true;
      const remaining = (this.openArtifacts.get(key) ?? 1) - 1;
      if (remaining <= 0) this.openArtifacts.delete(key);
      else this.openArtifacts.set(key, remaining);
    };
    stream.once('close', release);
    stream.once('error', release);
    return {
      artifact,
      stream,
      range
    };
  }

  summary() { return this.repository.summary(); }
  listArtifacts(limit?:number,offset?:number): RepresentationArtifact[] { return this.repository.listArtifacts(limit,offset); }
  setPinned(key: string, pinned: boolean): boolean { return this.repository.setPinned(key, pinned); }
  toolsReady(): boolean { return this.toolAvailable; }

  private pump(): void {
    while (!this.closing
        && this.active.size < this.config.representations.workers
        && this.queue.length > 0) {
      const work = this.queue.shift()!;
      this.active.add(work.key);
      void this.runWork(work).finally(() => {
        this.active.delete(work.key);
        this.pump();
      });
    }
  }

  private async runWork(work: QueuedWork): Promise<void> {
    const old = this.repository.job(work.key);
    const attempts = (old?.attempts ?? 0) + 1;
    this.repository.saveJob({
      artifactKey: work.key, mediaId: work.source.mediaId,
      sourceVersionTag: work.source.versionTag, profile: work.profile,
      state: 'running', attempts, error: '', updatedAt: Date.now()
    });
    const profile = representationProfile(work.profile);
    const finalPath = join(this.config.representations.cacheDir, `${work.key}.${profile.extension}`);
    const temporaryPath = join(
      this.config.representations.cacheDir,
      `.${work.key}.${process.pid}.${Date.now()}.${profile.extension}`
    );
    try {
      await this.locator.assertUnchanged(work.source);
      await this.adapter.transcode(work.source.absolutePath, temporaryPath, profile);
      const output = await this.adapter.probe(temporaryPath);
      await this.locator.assertUnchanged(work.source);
      const versionTag = await this.hashFile(temporaryPath);
      await rename(temporaryPath, finalPath);
      const now = Date.now();
      this.repository.saveArtifact({
        artifactKey: work.key, mediaId: work.source.mediaId,
        sourceVersionTag: work.source.versionTag, profile: work.profile,
        profileRevision: profile.revision, absolutePath: finalPath, fileSize: output.fileSize,
        contentType: output.contentType, versionTag, createdAt: now, lastAccessedAt: now, pinned: false
      });
      this.repository.saveJob({
        artifactKey: work.key, mediaId: work.source.mediaId,
        sourceVersionTag: work.source.versionTag, profile: work.profile,
        state: 'completed', attempts, error: '', updatedAt: now
      });
      await this.janitor.run().catch(() => {
        // The completed artifact remains valid; a later cleanup cycle can retry.
      });
    } catch (error) {
      await rm(temporaryPath, { force: true });
      this.repository.saveJob({
        artifactKey: work.key, mediaId: work.source.mediaId,
        sourceVersionTag: work.source.versionTag, profile: work.profile,
        state: 'failed', attempts,
        error: error instanceof Error ? error.message : String(error), updatedAt: Date.now()
      });
    }
  }

  private fallback(source: LocatedMediaFile): RepresentationFallback {
    const id = encodeURIComponent(source.mediaId);
    return {
      mediaId: source.mediaId, actualProfile: source.quality,
      streamUrl: `${this.config.publicBaseUrl}/media/stream/${id}`,
      downloadUrl: `${this.config.publicBaseUrl}/media/download/${id}`,
      versionTag: source.versionTag, contentType: source.contentType, fileSize: source.fileSize
    };
  }

  private async validArtifact(key: string): Promise<RepresentationArtifact | null> {
    const artifact = this.repository.artifact(key);
    if (!artifact) return null;
    try { await access(artifact.absolutePath); return artifact; }
    catch { this.repository.removeArtifact(key); return null; }
  }

  private async removeMissingRows(): Promise<void> {
    for (const artifact of this.repository.listArtifacts()) await this.validArtifact(artifact.artifactKey);
  }

  private protectedKeys(): ReadonlySet<string> {
    return new Set([...this.active, ...this.openArtifacts.keys()]);
  }

  private hashFile(path: string): Promise<string> {
    return new Promise((resolve, reject) => {
      const hash = createHash('sha256');
      const stream = createReadStream(path);
      stream.on('data', (chunk) => hash.update(chunk));
      stream.once('error', reject);
      stream.once('end', () => resolve(hash.digest('hex')));
    });
  }
}
