import type {
  CatalogChangePage,
  CatalogStats,
  ScanProgress,
  CatalogReconcileResult,
  CatalogSnapshot,
  CatalogTrack
} from './catalogTypes.js';
import type { MediaCatalogRepository } from './mediaCatalogRepository.js';
import { MediaCatalogScanner } from './mediaCatalogScanner.js';

export interface MediaCatalog {
  initialize(): Promise<CatalogReconcileResult | null>;
  reconcile(): Promise<CatalogReconcileResult>;
  refreshIfStale(): Promise<void>;
  snapshot(limit: number, offset: number): Promise<CatalogSnapshot>;
  search(query: string, limit: number, offset: number): Promise<CatalogSnapshot>;
  changesSince(revision: number, limit: number): Promise<CatalogChangePage>;
  findById(mediaId: string): Promise<CatalogTrack | null>;
  findMany(mediaIds: readonly string[]): Promise<CatalogTrack[]>;
  close(): Promise<void>;
  status(): { lastScanAt: string; lastScanError: string };
}

export class DefaultMediaCatalog implements MediaCatalog {
  private refreshPromise: Promise<CatalogReconcileResult> | null = null;
  private queued: Promise<CatalogReconcileResult> | null = null;
  private closing = false;
  private queuedFull = false;
  private started = 0;
  private durationMs = 0;
  private progress: ScanProgress = { inspected: 0, hashed: 0, reused: 0 };
  private lastResult: CatalogReconcileResult | null = null;
  private lastAttemptMs = 0;
  private lastScanAt = '';
  private lastScanError = '';

  constructor(
    private readonly repository: MediaCatalogRepository,
    private readonly scanner: MediaCatalogScanner,
    private readonly staleAfterMs: number
  ) {}

  async initialize(): Promise<CatalogReconcileResult | null> {
    await this.repository.initialize();
    try {
      return await this.reconcile();
    } catch (error) {
      this.lastScanError = error instanceof Error ? error.message : String(error);
      return null;
    }
  }

  recent(limit: number) {
    return this.repository.recent(limit);
  }
  stats(): CatalogStats {
    return this.repository.stats();
  }

  async reconcile(full = false): Promise<CatalogReconcileResult> {
    if (this.closing) throw new Error('Catalog is closing');
    // Publication may finish after the current walk visited its directory.
    // Serialize one follow-up scan for all mutations arriving during that walk.
    if (this.refreshPromise) {
      this.queuedFull ||= full;
      if (!this.queued) {
        const follow = () => {
          this.queued = null;
          const verify = this.queuedFull;
          this.queuedFull = false;
          return this.reconcile(verify);
        };
        this.queued = this.refreshPromise.then(follow, follow);
      }
      return this.queued;
    }
    this.started = Date.now();
    this.progress = { inspected: 0, hashed: 0, reused: 0 };
    this.lastAttemptMs = Date.now();
    this.refreshPromise = (async () => {
      try {
        await Promise.resolve(); // Install the in-flight promise before reading SQLite.
        const delta = await this.scanner.delta(this.repository.fingerprints(), this.progress, full);
        const result = await this.repository.reconcile(delta.observations, delta);
        this.lastResult = result;
        this.lastScanAt = new Date().toISOString();
        this.lastScanError = '';
        return result;
      } catch (error) {
        this.lastScanError = error instanceof Error ? error.message : String(error);
        throw error;
      } finally {
        this.durationMs = Date.now() - this.started;
        this.lastAttemptMs = Date.now();
        this.refreshPromise = null;
      }
    })();
    return this.refreshPromise;
  }

  async refreshIfStale(): Promise<void> {
    if (this.closing || this.refreshPromise || Date.now() - this.lastAttemptMs < this.staleAfterMs) return;
    try {
      await this.reconcile();
    } catch {
      // Reads continue from the last successful catalog after a scan failure.
    }
  }

  async snapshot(limit: number, offset: number): Promise<CatalogSnapshot> {
    void this.refreshIfStale();
    return this.repository.snapshot(limit, offset);
  }

  async search(query: string, limit: number, offset: number): Promise<CatalogSnapshot> {
    void this.refreshIfStale();
    return this.repository.search(query, limit, offset);
  }

  async changesSince(revision: number, limit: number): Promise<CatalogChangePage> {
    void this.refreshIfStale();
    return this.repository.changesSince(revision, limit);
  }

  async findById(mediaId: string): Promise<CatalogTrack | null> {
    return this.repository.findById(mediaId);
  }

  async findMany(mediaIds: readonly string[]): Promise<CatalogTrack[]> {
    return this.repository.findMany(mediaIds);
  }

  async close(): Promise<void> {
    this.closing = true;
    await Promise.allSettled([this.refreshPromise, this.queued]);
    await this.repository.close();
  }

  status() {
    return {
      lastScanAt: this.lastScanAt,
      lastScanError: this.lastScanError,
      running: !!this.refreshPromise,
      durationMs: this.refreshPromise ? Date.now() - this.started : this.durationMs,
      ...this.progress,
      result: this.lastResult
    };
  }
}
