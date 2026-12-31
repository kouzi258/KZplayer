import Database from 'better-sqlite3';
import { mkdirSync } from 'node:fs';
import { dirname } from 'node:path';
import type { RepresentationRepository } from './representationRepository.js';
import type {
  RepresentationArtifact,
  RepresentationJob,
  RepresentationJobState,
  RepresentationProfile
} from './representationTypes.js';

interface ArtifactRow {
  artifact_key: string; media_id: string; source_version_tag: string; profile: string;
  profile_revision: number; absolute_path: string; file_size: number; content_type: string;
  version_tag: string; created_at: number; last_accessed_at: number; pinned: number;
}
interface JobRow {
  artifact_key: string; media_id: string; source_version_tag: string; profile: string;
  state: string; attempts: number; error: string; updated_at: number;
}

export class SqliteRepresentationRepository implements RepresentationRepository {
  private database: Database.Database | null = null;
  constructor(private readonly databasePath: string) {}

  initialize(): void {
    mkdirSync(dirname(this.databasePath), { recursive: true });
    this.database = new Database(this.databasePath);
    this.database.pragma('journal_mode = WAL');
    this.database.exec(`
      CREATE TABLE IF NOT EXISTS representation_artifacts (
        artifact_key TEXT PRIMARY KEY, media_id TEXT NOT NULL, source_version_tag TEXT NOT NULL,
        profile TEXT NOT NULL, profile_revision INTEGER NOT NULL, absolute_path TEXT NOT NULL,
        file_size INTEGER NOT NULL, content_type TEXT NOT NULL, version_tag TEXT NOT NULL,
        created_at INTEGER NOT NULL, last_accessed_at INTEGER NOT NULL, pinned INTEGER NOT NULL DEFAULT 0
      );
      CREATE INDEX IF NOT EXISTS idx_rep_artifacts_lru
        ON representation_artifacts(pinned, last_accessed_at);
      CREATE TABLE IF NOT EXISTS representation_jobs (
        artifact_key TEXT PRIMARY KEY, media_id TEXT NOT NULL, source_version_tag TEXT NOT NULL,
        profile TEXT NOT NULL, state TEXT NOT NULL, attempts INTEGER NOT NULL DEFAULT 0,
        error TEXT NOT NULL DEFAULT '', updated_at INTEGER NOT NULL
      );
    `);
  }

  close(): void { this.database?.close(); this.database = null; }

  artifact(key: string): RepresentationArtifact | null {
    const row = this.db().prepare('SELECT * FROM representation_artifacts WHERE artifact_key = ?')
      .get(key) as ArtifactRow | undefined;
    return row ? this.mapArtifact(row) : null;
  }

  saveArtifact(value: RepresentationArtifact): void {
    this.db().prepare(`INSERT INTO representation_artifacts
      (artifact_key,media_id,source_version_tag,profile,profile_revision,absolute_path,file_size,
       content_type,version_tag,created_at,last_accessed_at,pinned)
      VALUES (@artifactKey,@mediaId,@sourceVersionTag,@profile,@profileRevision,@absolutePath,@fileSize,
       @contentType,@versionTag,@createdAt,@lastAccessedAt,@pinned)
      ON CONFLICT(artifact_key) DO UPDATE SET absolute_path=excluded.absolute_path,
       file_size=excluded.file_size,content_type=excluded.content_type,version_tag=excluded.version_tag,
       last_accessed_at=excluded.last_accessed_at`).run({ ...value, pinned: value.pinned ? 1 : 0 });
  }

  touchArtifact(key: string, now: number): void {
    this.db().prepare('UPDATE representation_artifacts SET last_accessed_at=? WHERE artifact_key=?')
      .run(now, key);
  }

  summary() {
    return this.db().prepare('SELECT count(*) count,coalesce(sum(file_size),0) bytes,coalesce(sum(pinned),0) pinned FROM representation_artifacts')
      .get() as {count:number; bytes:number; pinned:number};
  }
  listArtifacts(limit=-1,offset=0): RepresentationArtifact[] {
    return (this.db().prepare('SELECT * FROM representation_artifacts ORDER BY last_accessed_at DESC,artifact_key LIMIT ? OFFSET ?')
      .all(limit,offset) as ArtifactRow[]).map((row) => this.mapArtifact(row));
  }

  removeArtifact(key: string): void {
    this.db().prepare('DELETE FROM representation_artifacts WHERE artifact_key=?').run(key);
  }

  setPinned(key: string, pinned: boolean): boolean {
    return this.db().prepare('UPDATE representation_artifacts SET pinned=? WHERE artifact_key=?')
      .run(pinned ? 1 : 0, key).changes > 0;
  }

  job(key: string): RepresentationJob | null {
    const row = this.db().prepare('SELECT * FROM representation_jobs WHERE artifact_key=?')
      .get(key) as JobRow | undefined;
    return row ? this.mapJob(row) : null;
  }

  saveJob(value: RepresentationJob): void {
    this.db().prepare(`INSERT INTO representation_jobs
      (artifact_key,media_id,source_version_tag,profile,state,attempts,error,updated_at)
      VALUES (@artifactKey,@mediaId,@sourceVersionTag,@profile,@state,@attempts,@error,@updatedAt)
      ON CONFLICT(artifact_key) DO UPDATE SET state=excluded.state,attempts=excluded.attempts,
       error=excluded.error,updated_at=excluded.updated_at`).run(value);
  }

  recoverInterrupted(now: number): void {
    this.db().prepare("UPDATE representation_jobs SET state='queued',updated_at=? WHERE state='running'")
      .run(now);
  }

  private db(): Database.Database {
    if (!this.database) throw new Error('representation repository is not initialized');
    return this.database;
  }
  private mapArtifact(row: ArtifactRow): RepresentationArtifact {
    return {
      artifactKey: row.artifact_key, mediaId: row.media_id,
      sourceVersionTag: row.source_version_tag, profile: row.profile as RepresentationProfile,
      profileRevision: row.profile_revision, absolutePath: row.absolute_path,
      fileSize: row.file_size, contentType: row.content_type, versionTag: row.version_tag,
      createdAt: row.created_at, lastAccessedAt: row.last_accessed_at, pinned: row.pinned !== 0
    };
  }
  private mapJob(row: JobRow): RepresentationJob {
    return {
      artifactKey: row.artifact_key, mediaId: row.media_id,
      sourceVersionTag: row.source_version_tag, profile: row.profile as RepresentationProfile,
      state: row.state as RepresentationJobState, attempts: row.attempts,
      error: row.error, updatedAt: row.updated_at
    };
  }
}
