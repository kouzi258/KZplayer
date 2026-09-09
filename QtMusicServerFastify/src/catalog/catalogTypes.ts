export type CatalogChangeKind = 'upsert' | 'remove';

export interface CatalogObservation {
  mediaId: string;
  relativePath: string;
  title: string;
  artist: string;
  album: string;
  durationMs: number;
  fileSize: number;
  contentType: string;
  modifiedMs: number;
  lastModified: string;
  versionTag: string;
  contentHash: string;
  quality: string;
}

export interface CatalogTrack extends CatalogObservation {
  available: boolean;
  createdAt: string;
  updatedAt: string;
}

export interface CatalogSnapshot {
  revision: number;
  total: number;
  tracks: CatalogTrack[];
}

export interface CatalogChange {
  revision: number;
  sequence: number;
  kind: CatalogChangeKind;
  mediaId: string;
  versionTag: string;
  track: CatalogTrack;
  changedAt: string;
}

export interface CatalogChangePage {
  fromRevision: number;
  toRevision: number;
  currentRevision: number;
  hasMore: boolean;
  changes: CatalogChange[];
}

export interface CatalogReconcileResult {
  revision: number;
  changed: boolean;
  inserted: number;
  updated: number;
  removed: number;
  available: number;
}
