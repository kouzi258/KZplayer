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

export interface ScanProgress { inspected: number; hashed: number; reused: number; }
export interface CatalogDelta {
  observations: CatalogObservation[];
  removed: string[];
  stamps: Map<string,string>;
}
export interface CatalogStats {
  revision: number;
  total: number;
  bytes: number;
  artists: number;
  albums: number;
  formats: Array<{ quality: string; count: number; bytes: number }>;
}
