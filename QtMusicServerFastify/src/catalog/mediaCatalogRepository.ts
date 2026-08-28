import type {
  CatalogChangePage,
  CatalogObservation,
  CatalogReconcileResult,
  CatalogSnapshot,
  CatalogTrack
} from './catalogTypes.js';

export interface MediaCatalogRepository {
  initialize(): Promise<void>;
  reconcile(observations: readonly CatalogObservation[]): Promise<CatalogReconcileResult>;
  snapshot(limit: number, offset: number): Promise<CatalogSnapshot>;
  search(query: string, limit: number, offset: number): Promise<CatalogSnapshot>;
  changesSince(revision: number, limit: number): Promise<CatalogChangePage>;
  findById(mediaId: string): Promise<CatalogTrack | null>;
  findMany(mediaIds: readonly string[]): Promise<CatalogTrack[]>;
  close(): Promise<void>;
}
