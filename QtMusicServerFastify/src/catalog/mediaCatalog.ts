import type {
  CatalogChangePage,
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

  async reconcile(): Promise<CatalogReconcileResult> {
    if (this.refreshPromise) return this.refreshPromise;
    this.lastAttemptMs = Date.now();
    this.refreshPromise = (async () => {
      try {
        const observations = await this.scanner.scan();
        const result = await this.repository.reconcile(observations);
        this.lastScanAt = new Date().toISOString();
        this.lastScanError = '';
        return result;
      } catch (error) {
        this.lastScanError = error instanceof Error ? error.message : String(error);
        throw error;
      } finally {
        this.refreshPromise = null;
      }
    })();
    return this.refreshPromise;
  }

  async refreshIfStale(): Promise<void> {
    if (Date.now() - this.lastAttemptMs < this.staleAfterMs) return;
    try {
      await this.reconcile();
    } catch {
      // Reads continue from the last successful catalog after a scan failure.
    }
  }

  async snapshot(limit: number, offset: number): Promise<CatalogSnapshot> {
    await this.refreshIfStale();
    return this.repository.snapshot(limit, offset);
  }

  async search(query: string, limit: number, offset: number): Promise<CatalogSnapshot> {
    await this.refreshIfStale();
    return this.repository.search(query, limit, offset);
  }

  async changesSince(revision: number, limit: number): Promise<CatalogChangePage> {
    await this.refreshIfStale();
    return this.repository.changesSince(revision, limit);
  }

  async findById(mediaId: string): Promise<CatalogTrack | null> {
    return this.repository.findById(mediaId);
  }

  async findMany(mediaIds: readonly string[]): Promise<CatalogTrack[]> {
    return this.repository.findMany(mediaIds);
  }

  async close(): Promise<void> {
    await this.repository.close();
  }

  status(): { lastScanAt: string; lastScanError: string } {
    return { lastScanAt: this.lastScanAt, lastScanError: this.lastScanError };
  }
}
