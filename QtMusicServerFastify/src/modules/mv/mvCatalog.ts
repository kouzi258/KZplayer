import { createHash, randomUUID } from 'node:crypto';
import { mkdir, readdir, readFile, realpath, rename, stat, writeFile, open } from 'node:fs/promises';
import { basename, extname, isAbsolute, join, relative, sep } from 'node:path';
import type { MediaCatalog } from '../../catalog/mediaCatalog.js';
import type { CatalogTrack } from '../../catalog/catalogTypes.js';
import type { AppConfig } from '../../core/config.js';

const types: Record<string, string> = {
  '.mp4': 'video/mp4', '.m4v': 'video/mp4', '.webm': 'video/webm', '.mkv': 'video/x-matroska',
  '.mov': 'video/quicktime', '.avi': 'video/x-msvideo', '.ts': 'video/mp2t', '.mpeg': 'video/mpeg',
  '.mpg': 'video/mpeg', '.wmv': 'video/x-ms-wmv', '.flv': 'video/x-flv'
};
const digest = (value: string) => createHash('sha256').update(value).digest('hex');
const stem = (path: string) => path.slice(0, path.length - extname(path).length);
const key = (value: string) => value.normalize('NFKC').toLocaleLowerCase('en-US').trim()
  .replace(/(?:[\[（(【]\s*mv\s*[\]）)】]|\s+mv)$/iu, '').replace(/[\s_\-–—]+/gu, '');

export interface MvFile {
  relativePath: string;
  fileSize: number;
  contentType: string;
  versionTag: string;
  lastModified: string;
}
export interface MvRecord extends MvFile {
  mvId: string;
  musicId: string;
  title: string;
  binding: 'manual' | 'automatic';
}
export class MvChangedError extends Error {}

export class MvCatalog {
  private records: MvRecord[] = [];
  private files: MvFile[] = [];
  private bindings: Record<string, string | null> = {};
  private scan: Promise<void> | null = null;
  private mutations: Promise<unknown> = Promise.resolve();
  private lastScan = 0;
  private timer: ReturnType<typeof setInterval> | undefined;
  private readonly manifest: string;
  constructor(private readonly audio: MediaCatalog, private readonly config: AppConfig) {
    this.manifest = join(config.dataDir, 'mv-bindings.json');
  }
  async initialize(): Promise<void> {
    try {
      await mkdir(this.config.mvDirectory, { recursive: true });
      await this.refresh(true);
    } catch { /* MV is optional: a missing/unreadable directory must not stop audio or account services. */ }
    this.timer = setInterval(() => void this.refresh(true).catch(() => {}), this.config.catalogRescanSeconds * 1000);
    this.timer.unref();
  }
  async close(): Promise<void> {
    if (this.timer) clearInterval(this.timer);
    await this.mutations.catch(() => {});
    await this.scan;
  }
  async refresh(force = false): Promise<void> {
    if (this.scan) return this.scan;
    if (!force && Date.now() - this.lastScan < this.config.catalogRescanSeconds * 1000) return;
    this.scan = this.scanFiles().finally(() => { this.scan = null; });
    return this.scan;
  }
  snapshot() {
    return { revision: digest(JSON.stringify(this.records)), records: [...this.records] };
  }
  adminSnapshot() { return { ...this.snapshot(), files: [...this.files], bindings: { ...this.bindings } }; }
  forMusic(musicId: string) { return this.records.find((record) => record.musicId === musicId) ?? null; }
  byId(mvId: string) { return this.records.find((record) => record.mvId === mvId) ?? null; }
  payload(record: MvRecord) {
    return {
      mv_id: record.mvId, music_id: record.musicId, title: record.title,
      stream_url: `${this.config.publicBaseUrl.replace(/\/+$/u, '')}/media/mv/${record.mvId}?v=${record.versionTag}`,
      file_size: record.fileSize, content_type: record.contentType, version_tag: record.versionTag,
      etag: `"${record.versionTag}"`, last_modified: record.lastModified, accepts_ranges: true
    };
  }
  async setBinding(musicId: string, path: string | null | undefined): Promise<void> {
    const action = this.mutations.catch(() => {}).then(async () => {
      if (!await this.audio.findById(musicId)) throw new Error('music not found');
      if (typeof path === 'string') await this.safePath(path);
      await this.scan?.catch(() => {});
      const next = { ...this.bindings };
      if (path === undefined) delete next[musicId]; else next[musicId] = path;
      const temporary = `${this.manifest}.${randomUUID()}.tmp`;
      await writeFile(temporary, JSON.stringify({ version: 1, bindings: next }, null, 2), { mode: 0o600 });
      await rename(temporary, this.manifest);
      await this.scan?.catch(() => {});
      await this.refresh(true);
    });
    this.mutations = action;
    return action;
  }
  async openRecord(record: MvRecord) {
    const path = await this.safePath(record.relativePath);
    const handle = await open(path, 'r');
    try {
      const info = await handle.stat();
      if (this.fileVersion(record.relativePath, info) !== record.versionTag) throw new MvChangedError('MV changed');
      return handle;
    } catch (error) { await handle.close(); throw error; }
  }
  private fileVersion(path: string, info: { size: number; mtimeMs: number; ctimeMs: number; ino: number }) {
    return digest(`${path}\0${info.size}\0${info.mtimeMs}\0${info.ctimeMs}\0${info.ino}`);
  }
  private async safePath(path: string): Promise<string> {
    if (!path || isAbsolute(path) || path.includes('\\') || /^[a-z]:/iu.test(path)
        || path.split('/').some((part) => !part || part === '..' || part === '.') || !types[extname(path).toLowerCase()])
      throw new Error('invalid MV relative path');
    const root = await realpath(this.config.mvDirectory);
    let current = root;
    // Check every component: do not serve symlinks, including ones pointing inside the root.
    for (const part of path.split('/')) {
      const entries = await readdir(current, { withFileTypes: true });
      const entry = entries.find((candidate) => candidate.name === part);
      if (!entry || entry.isSymbolicLink()) throw Object.assign(new Error('MV file not found'), { code: 'ENOENT' });
      current = join(current, part);
    }
    const final = await realpath(current);
    const rel = relative(root, final);
    if (!rel || rel.startsWith(`..${sep}`) || rel === '..' || isAbsolute(rel) || !(await stat(final)).isFile())
      throw new Error('invalid MV relative path');
    return final;
  }
  private async scanFiles(): Promise<void> {
    let bindings: Record<string, string | null> = {};
    try {
      const raw = JSON.parse(await readFile(this.manifest, 'utf8')) as { version?: number; bindings?: unknown };
      if (raw.version !== 1 || !raw.bindings || typeof raw.bindings !== 'object' || Array.isArray(raw.bindings))
        throw new Error('invalid MV binding manifest');
      for (const [id, value] of Object.entries(raw.bindings)) {
        if (value !== null && typeof value !== 'string') throw new Error('invalid MV binding manifest');
        bindings[id] = value as string | null;
      }
    } catch (error) { if ((error as NodeJS.ErrnoException).code !== 'ENOENT') throw error; }
    const root = await realpath(this.config.mvDirectory);
    const files: MvFile[] = [];
    const walk = async (directory: string) => {
      for (const entry of await readdir(directory, { withFileTypes: true })) {
        if (entry.isSymbolicLink()) continue;
        const path = join(directory, entry.name);
        if (entry.isDirectory()) { await walk(path); continue; }
        const contentType = types[extname(entry.name).toLowerCase()];
        if (!entry.isFile() || !contentType) continue;
        const info = await stat(path);
        if (info.size <= 0) continue;
        const relativePath = relative(root, path).split(sep).join('/');
        files.push({ relativePath, fileSize: info.size, contentType,
          versionTag: this.fileVersion(relativePath, info), lastModified: info.mtime.toUTCString() });
        if (files.length > 10000) throw new Error('MV directory exceeds 10000 files');
      }
    };
    await walk(root);
    files.sort((a, b) => a.relativePath.localeCompare(b.relativePath));
    const tracks: CatalogTrack[] = [];
    for (let offset = 0; ; offset += 5000) {
      const page = await this.audio.snapshot(5000, offset);
      tracks.push(...page.tracks);
      if (offset + page.tracks.length >= page.total || !page.tracks.length) break;
    }
    const indexes = Array.from({ length: 4 }, () => new Map<string, Set<string>>());
    const add = (index: number, name: string, id: string) => {
      const normalized = key(name);
      if (!normalized) return;
      const ids = indexes[index]!.get(normalized) ?? new Set<string>(); ids.add(id); indexes[index]!.set(normalized, ids);
    };
    for (const track of tracks) {
      add(0, stem(track.relativePath), track.mediaId); add(1, stem(basename(track.relativePath)), track.mediaId);
      if (track.artist) { add(2, `${track.artist} - ${track.title}`, track.mediaId); add(2, `${track.title} - ${track.artist}`, track.mediaId); }
      add(3, track.title, track.mediaId);
    }
    const matches = new Map<string, MvFile[]>();
    for (const file of files) {
      const names = [stem(file.relativePath), stem(basename(file.relativePath)), stem(basename(file.relativePath)), stem(basename(file.relativePath))];
      for (let level = 0; level < indexes.length; level++) {
        const candidates = indexes[level]!.get(key(names[level]!));
        if (!candidates?.size) continue;
        if (candidates.size === 1) {
          const id = [...candidates][0]!;
          matches.set(id, [...(matches.get(id) ?? []), file]);
        }
        break; // Ambiguous higher-confidence matches never fall through to guessing.
      }
    }
    const records: MvRecord[] = [];
    for (const track of tracks) {
      const manual = Object.hasOwn(bindings, track.mediaId);
      const candidates = matches.get(track.mediaId) ?? [];
      const file = manual ? files.find((candidate) => candidate.relativePath === bindings[track.mediaId])
        : candidates.length === 1 ? candidates[0] : undefined;
      if (!file) continue;
      records.push({ ...file, musicId: track.mediaId, mvId: digest(`${track.mediaId}\0${file.relativePath}`).slice(0, 32),
        title: track.title, binding: manual ? 'manual' : 'automatic' });
    }
    records.sort((a, b) => a.mvId.localeCompare(b.mvId));
    this.files = files; this.records = records; this.bindings = bindings; this.lastScan = Date.now();
  }
}
