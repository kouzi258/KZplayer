import { mkdir } from 'node:fs/promises';
import { dirname } from 'node:path';
import Database from 'better-sqlite3';
import type {
  CatalogChange,
  CatalogChangeKind,
  CatalogChangePage,
  CatalogObservation,
  CatalogReconcileResult,
  CatalogSnapshot,
  CatalogTrack
} from '../catalogTypes.js';
import type { MediaCatalogRepository } from '../mediaCatalogRepository.js';

const schemaVersion = 2;

type TrackRow = {
  media_id: string;
  relative_path: string;
  title: string;
  artist: string;
  album: string;
  duration_ms: number;
  file_size: number;
  content_type: string;
  modified_ms: number;
  last_modified: string;
  version_tag: string;
  content_hash: string;
  quality: string;
  available: number;
  created_at: string;
  updated_at: string;
};

type ChangeRow = {
  revision: number;
  sequence: number;
  change_kind: CatalogChangeKind;
  media_id: string;
  version_tag: string;
  payload_json: string;
  changed_at: string;
};

function nowIso(): string {
  return new Date().toISOString();
}

function boundedLimit(value: number, maximum = 5000): number {
  return Math.max(1, Math.min(maximum, Math.trunc(value) || 1));
}

function trackFromRow(row: TrackRow): CatalogTrack {
  return {
    mediaId: row.media_id,
    relativePath: row.relative_path,
    title: row.title,
    artist: row.artist,
    album: row.album,
    durationMs: row.duration_ms,
    fileSize: row.file_size,
    contentType: row.content_type,
    modifiedMs: row.modified_ms,
    lastModified: row.last_modified,
    versionTag: row.version_tag,
    contentHash: row.content_hash,
    quality: row.quality,
    available: row.available !== 0,
    createdAt: row.created_at,
    updatedAt: row.updated_at
  };
}

function trackFromObservation(
  observation: CatalogObservation,
  createdAt: string,
  updatedAt: string,
  available = true
): CatalogTrack {
  return { ...observation, available, createdAt, updatedAt };
}

function sameTrack(track: CatalogTrack, observation: CatalogObservation): boolean {
  return track.available
    && track.relativePath === observation.relativePath
    && track.title === observation.title
    && track.artist === observation.artist
    && track.album === observation.album
    && track.durationMs === observation.durationMs
    && track.fileSize === observation.fileSize
    && track.contentType === observation.contentType
    && track.modifiedMs === observation.modifiedMs
    && track.lastModified === observation.lastModified
    && track.versionTag === observation.versionTag
    && track.contentHash === observation.contentHash
    && track.quality === observation.quality;
}

export class SqliteMediaCatalogRepository implements MediaCatalogRepository {
  private database: Database.Database | null = null;

  constructor(private readonly databasePath: string) {}

  async initialize(): Promise<void> {
    if (this.database) return;
    await mkdir(dirname(this.databasePath), { recursive: true });
    const database = new Database(this.databasePath);
    database.pragma('journal_mode = WAL');
    database.pragma('foreign_keys = ON');
    database.pragma('busy_timeout = 3000');
    database.exec(`
      CREATE TABLE IF NOT EXISTS catalog_meta (
        key TEXT PRIMARY KEY,
        value TEXT NOT NULL
      );
      CREATE TABLE IF NOT EXISTS catalog_tracks (
        media_id TEXT PRIMARY KEY,
        relative_path TEXT NOT NULL UNIQUE,
        title TEXT NOT NULL,
        artist TEXT NOT NULL,
        album TEXT NOT NULL,
        duration_ms INTEGER NOT NULL DEFAULT 0,
        file_size INTEGER NOT NULL,
        content_type TEXT NOT NULL,
        modified_ms INTEGER NOT NULL,
        last_modified TEXT NOT NULL,
        version_tag TEXT NOT NULL,
        content_hash TEXT NOT NULL DEFAULT '',
        quality TEXT NOT NULL,
        available INTEGER NOT NULL DEFAULT 1,
        created_at TEXT NOT NULL,
        updated_at TEXT NOT NULL
      );
      CREATE INDEX IF NOT EXISTS idx_catalog_tracks_available_title
        ON catalog_tracks(available, title, artist);
      CREATE INDEX IF NOT EXISTS idx_catalog_tracks_relative_path
        ON catalog_tracks(relative_path);
      CREATE TABLE IF NOT EXISTS catalog_changes (
        revision INTEGER NOT NULL,
        sequence INTEGER NOT NULL,
        change_kind TEXT NOT NULL CHECK(change_kind IN ('upsert', 'remove')),
        media_id TEXT NOT NULL,
        version_tag TEXT NOT NULL,
        payload_json TEXT NOT NULL,
        changed_at TEXT NOT NULL,
        PRIMARY KEY(revision, sequence)
      );
      CREATE INDEX IF NOT EXISTS idx_catalog_changes_revision
        ON catalog_changes(revision, sequence);
    `);
    database.prepare(
      `INSERT OR IGNORE INTO catalog_meta(key, value) VALUES ('schema_version', ?)`
    ).run(String(schemaVersion));
    database.prepare(
      `INSERT OR IGNORE INTO catalog_meta(key, value) VALUES ('current_revision', '0')`
    ).run();
    const version = Number((database.prepare(
      `SELECT value FROM catalog_meta WHERE key = 'schema_version'`
    ).get() as { value: string }).value);
    if (version === 1) {
      database.exec(`ALTER TABLE catalog_tracks ADD COLUMN content_hash TEXT NOT NULL DEFAULT ''`);
      database.prepare(
        `UPDATE catalog_meta SET value = ? WHERE key = 'schema_version'`
      ).run(String(schemaVersion));
    } else if (version !== schemaVersion) {
      database.close();
      throw new Error(`Unsupported media catalog schema version: ${version}`);
    }
    this.database = database;
  }

  async reconcile(observations: readonly CatalogObservation[]): Promise<CatalogReconcileResult> {
    const database = this.requireDatabase();
    const reconcileTransaction = database.transaction((input: readonly CatalogObservation[]) => {
      const at = nowIso();
      const currentRevision = this.currentRevision(database);
      const existingRows = database.prepare('SELECT * FROM catalog_tracks').all() as TrackRow[];
      const existing = new Map(existingRows.map((row) => {
        const track = trackFromRow(row);
        return [track.mediaId, track] as const;
      }));
      const observedIds = new Set<string>();
      const pending: Array<{ kind: CatalogChangeKind; track: CatalogTrack }> = [];
      let inserted = 0;
      let updated = 0;
      let removed = 0;

      for (const observation of [...input].sort((a, b) => a.mediaId.localeCompare(b.mediaId))) {
        if (observedIds.has(observation.mediaId)) {
          throw new Error(`Duplicate media ID during scan: ${observation.mediaId}`);
        }
        observedIds.add(observation.mediaId);
        const previous = existing.get(observation.mediaId);
        if (previous && sameTrack(previous, observation)) continue;
        const next = trackFromObservation(observation, previous?.createdAt ?? at, at);
        pending.push({ kind: 'upsert', track: next });
        if (previous) updated += 1;
        else inserted += 1;
      }

      for (const previous of existing.values()) {
        if (!previous.available || observedIds.has(previous.mediaId)) continue;
        pending.push({ kind: 'remove', track: { ...previous, available: false, updatedAt: at } });
        removed += 1;
      }

      if (pending.length === 0) {
        return {
          revision: currentRevision,
          changed: false,
          inserted,
          updated,
          removed,
          available: existingRows.filter((row) => row.available !== 0).length
        } satisfies CatalogReconcileResult;
      }

      const nextRevision = currentRevision + 1;
      const upsert = database.prepare(`
        INSERT INTO catalog_tracks(
          media_id, relative_path, title, artist, album, duration_ms, file_size,
          content_type, modified_ms, last_modified, version_tag, content_hash, quality,
          available, created_at, updated_at
        ) VALUES (
          @mediaId, @relativePath, @title, @artist, @album, @durationMs, @fileSize,
          @contentType, @modifiedMs, @lastModified, @versionTag, @contentHash, @quality,
          @available, @createdAt, @updatedAt
        )
        ON CONFLICT(media_id) DO UPDATE SET
          relative_path=excluded.relative_path,
          title=excluded.title,
          artist=excluded.artist,
          album=excluded.album,
          duration_ms=excluded.duration_ms,
          file_size=excluded.file_size,
          content_type=excluded.content_type,
          modified_ms=excluded.modified_ms,
          last_modified=excluded.last_modified,
          version_tag=excluded.version_tag,
          content_hash=excluded.content_hash,
          quality=excluded.quality,
          available=excluded.available,
          updated_at=excluded.updated_at
      `);
      const insertChange = database.prepare(`
        INSERT INTO catalog_changes(
          revision, sequence, change_kind, media_id, version_tag, payload_json, changed_at
        ) VALUES (?, ?, ?, ?, ?, ?, ?)
      `);
      pending.sort((left, right) => left.track.mediaId.localeCompare(right.track.mediaId));
      pending.forEach((change, sequence) => {
        upsert.run({ ...change.track, available: change.track.available ? 1 : 0 });
        insertChange.run(
          nextRevision,
          sequence,
          change.kind,
          change.track.mediaId,
          change.track.versionTag,
          JSON.stringify(change.track),
          at
        );
      });
      database.prepare(
        `UPDATE catalog_meta SET value = ? WHERE key = 'current_revision'`
      ).run(String(nextRevision));
      const available = Number((database.prepare(
        'SELECT COUNT(*) AS count FROM catalog_tracks WHERE available = 1'
      ).get() as { count: number }).count);
      return {
        revision: nextRevision,
        changed: true,
        inserted,
        updated,
        removed,
        available
      } satisfies CatalogReconcileResult;
    });
    return reconcileTransaction(observations);
  }

  async snapshot(limit: number, offset: number): Promise<CatalogSnapshot> {
    const database = this.requireDatabase();
    const safeLimit = boundedLimit(limit);
    const safeOffset = Math.max(0, Math.trunc(offset) || 0);
    const rows = database.prepare(`
      SELECT * FROM catalog_tracks
      WHERE available = 1
      ORDER BY title COLLATE NOCASE, artist COLLATE NOCASE, media_id
      LIMIT ? OFFSET ?
    `).all(safeLimit, safeOffset) as TrackRow[];
    const total = Number((database.prepare(
      'SELECT COUNT(*) AS count FROM catalog_tracks WHERE available = 1'
    ).get() as { count: number }).count);
    return {
      revision: this.currentRevision(database),
      total,
      tracks: rows.map(trackFromRow)
    };
  }

  async search(query: string, limit: number, offset: number): Promise<CatalogSnapshot> {
    const database = this.requireDatabase();
    const safeLimit = boundedLimit(limit);
    const safeOffset = Math.max(0, Math.trunc(offset) || 0);
    const needle = `%${query.trim()}%`;
    const where = `available = 1 AND (title LIKE ? COLLATE NOCASE
      OR artist LIKE ? COLLATE NOCASE OR album LIKE ? COLLATE NOCASE)`;
    const rows = database.prepare(`
      SELECT * FROM catalog_tracks WHERE ${where}
      ORDER BY title COLLATE NOCASE, artist COLLATE NOCASE, media_id
      LIMIT ? OFFSET ?
    `).all(needle, needle, needle, safeLimit, safeOffset) as TrackRow[];
    const total = Number((database.prepare(
      `SELECT COUNT(*) AS count FROM catalog_tracks WHERE ${where}`
    ).get(needle, needle, needle) as { count: number }).count);
    return {
      revision: this.currentRevision(database),
      total,
      tracks: rows.map(trackFromRow)
    };
  }

  async changesSince(revision: number, limit: number): Promise<CatalogChangePage> {
    const database = this.requireDatabase();
    const fromRevision = Math.max(0, Math.trunc(revision) || 0);
    const safeLimit = boundedLimit(limit);
    const revisions = database.prepare(`
      SELECT revision, COUNT(*) AS count
      FROM catalog_changes
      WHERE revision > ?
      GROUP BY revision
      ORDER BY revision
    `).all(fromRevision) as Array<{ revision: number; count: number }>;
    const selected: number[] = [];
    let selectedCount = 0;
    for (const row of revisions) {
      if (selected.length > 0 && selectedCount + row.count > safeLimit) break;
      selected.push(row.revision);
      selectedCount += row.count;
      if (selectedCount >= safeLimit) break;
    }
    const hasMore = selected.length < revisions.length;
    const rows = selected.length === 0
      ? []
      : database.prepare(`
          SELECT * FROM catalog_changes
          WHERE revision IN (${selected.map(() => '?').join(',')})
          ORDER BY revision, sequence
        `).all(...selected) as ChangeRow[];
    const changes: CatalogChange[] = rows.map((row) => ({
      revision: row.revision,
      sequence: row.sequence,
      kind: row.change_kind,
      mediaId: row.media_id,
      versionTag: row.version_tag,
      track: JSON.parse(row.payload_json) as CatalogTrack,
      changedAt: row.changed_at
    }));
    return {
      fromRevision,
      toRevision: selected.at(-1) ?? fromRevision,
      currentRevision: this.currentRevision(database),
      hasMore,
      changes
    };
  }

  async findById(mediaId: string): Promise<CatalogTrack | null> {
    const row = this.requireDatabase().prepare(
      'SELECT * FROM catalog_tracks WHERE media_id = ? AND available = 1'
    ).get(mediaId) as TrackRow | undefined;
    return row ? trackFromRow(row) : null;
  }

  async findMany(mediaIds: readonly string[]): Promise<CatalogTrack[]> {
    const ids = [...new Set(mediaIds.filter(Boolean))];
    if (ids.length === 0) return [];
    const placeholders = ids.map(() => '?').join(',');
    const rows = this.requireDatabase().prepare(
      `SELECT * FROM catalog_tracks WHERE available = 1 AND media_id IN (${placeholders})`
    ).all(...ids) as TrackRow[];
    const tracks = new Map(rows.map((row) => {
      const track = trackFromRow(row);
      return [track.mediaId, track] as const;
    }));
    return ids.flatMap((id) => {
      const track = tracks.get(id);
      return track ? [track] : [];
    });
  }

  async close(): Promise<void> {
    this.database?.close();
    this.database = null;
  }

  private requireDatabase(): Database.Database {
    if (!this.database) throw new Error('Media catalog repository is not initialized');
    return this.database;
  }

  private currentRevision(database: Database.Database): number {
    const row = database.prepare(
      `SELECT value FROM catalog_meta WHERE key = 'current_revision'`
    ).get() as { value: string };
    return Number(row.value) || 0;
  }
}
