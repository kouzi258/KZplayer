import { realpath, stat } from 'node:fs/promises';
import { basename, isAbsolute, relative, resolve, sep } from 'node:path';
import type { MediaCatalog } from '../../catalog/mediaCatalog.js';
import { catalogVersionTag } from '../../catalog/catalogIdentity.js';
import type { AppConfig } from '../../core/config.js';

export interface LocatedMediaFile {
  mediaId: string;
  absolutePath: string;
  relativePath: string;
  fileName: string;
  fileSize: number;
  contentType: string;
  quality: string;
  lastModified: Date;
  modifiedMs: number;
  versionTag: string;
  contentHash: string;
  etag: string;
}

export class MediaChangedError extends Error {
  constructor() {
    super('media changed since the catalog revision');
    this.name = 'MediaChangedError';
  }
}

export class CatalogMediaFileLocator {
  constructor(private readonly catalog: MediaCatalog, private readonly config: AppConfig) {}

  async locate(mediaId: string): Promise<LocatedMediaFile | null> {
    const music = await this.catalog.findById(mediaId);
    if (!music || !music.available) return null;
    try {
      const root = await realpath(resolve(this.config.musicDir));
      const requestedPath = resolve(root, music.relativePath);
      const relativePath = relative(root, requestedPath);
      if (!relativePath || this.escapesRoot(relativePath)) return null;
      const absolutePath = await realpath(requestedPath);
      if (this.escapesRoot(relative(root, absolutePath))) return null;
      const info = await stat(absolutePath);
      const modifiedMs = Math.trunc(info.mtimeMs);
      if (!info.isFile()
          || info.size !== music.fileSize
          || modifiedMs !== music.modifiedMs
          || catalogVersionTag(music.relativePath, info.size, modifiedMs, music.contentHash) !== music.versionTag) {
        throw new MediaChangedError();
      }
      return {
        mediaId,
        absolutePath,
        relativePath: music.relativePath,
        fileName: basename(music.relativePath),
        fileSize: info.size,
        contentType: music.contentType,
        quality: music.quality,
        lastModified: info.mtime,
        modifiedMs,
        contentHash: music.contentHash,
        versionTag: music.versionTag,
        etag: `"${music.versionTag}"`
      };
    } catch (error) {
      if (error instanceof MediaChangedError) throw error;
      return null;
    }
  }

  async assertUnchanged(file: LocatedMediaFile): Promise<void> {
    try {
      const current = await stat(file.absolutePath);
      const modifiedMs = Math.trunc(current.mtimeMs);
      if (!current.isFile()
          || current.size !== file.fileSize
          || modifiedMs !== file.modifiedMs
          || catalogVersionTag(file.relativePath, current.size, modifiedMs, file.contentHash) !== file.versionTag) {
        throw new MediaChangedError();
      }
    } catch (error) {
      if (error instanceof MediaChangedError) throw error;
      throw new MediaChangedError();
    }
  }

  private escapesRoot(value: string): boolean {
    return value === '..' || value.startsWith(`..${sep}`) || isAbsolute(value);
  }
}
