import type {
  CatalogChangePage,
  CatalogObservation,
  CatalogDelta,
  CatalogStats,
  CatalogReconcileResult,
  CatalogSnapshot,
  CatalogTrack
} from './catalogTypes.js';

export interface MediaCatalogRepository {
  initialize(): Promise<void>;
  fingerprints(): Map<string, string>;
  recent(limit: number): CatalogTrack[];
  stats(): CatalogStats;
  reconcile(
    observations: readonly CatalogObservation[],
    delta?: CatalogDelta
  ): Promise<CatalogReconcileResult>;
  snapshot(limit: number, offset: number): Promise<CatalogSnapshot>;
  search(query: string, limit: number, offset: number): Promise<CatalogSnapshot>;
  changesSince(revision: number, limit: number): Promise<CatalogChangePage>;
  findById(mediaId: string): Promise<CatalogTrack | null>;
  findMany(mediaIds: readonly string[]): Promise<CatalogTrack[]>;
  close(): Promise<void>;
}
