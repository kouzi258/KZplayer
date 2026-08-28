import { createReadStream, type ReadStream } from 'node:fs';
import { realpath, stat } from 'node:fs/promises';
import { basename, isAbsolute, relative, resolve, sep } from 'node:path';
import type { MediaCatalog } from '../../catalog/mediaCatalog.js';
import { catalogVersionTag } from '../../catalog/catalogIdentity.js';
import type { AppConfig } from '../../core/config.js';
import type { NormalizedByteRange } from './byteRangeParser.js';

export interface MediaFileDescriptor {
  fileName: string;
  fileSize: number;
  contentType: string;
  lastModified: Date;
  etag: string;
  versionTag: string;
}

interface MediaFileState {
  absolutePath: string;
  relativePath: string;
  modifiedMs: number;
}

export class MediaChangedError extends Error {
  constructor() {
    super('media changed since the catalog revision');
    this.name = 'MediaChangedError';
  }
}

export class MediaStreamService {
  private readonly fileStates = new WeakMap<MediaFileDescriptor, MediaFileState>();

  constructor(private readonly catalog: MediaCatalog, private readonly config: AppConfig) {}

  async describe(musicId: string): Promise<MediaFileDescriptor | null> {
    const music = await this.catalog.findById(musicId);
    if (!music) return null;

    try {
      const root = await realpath(resolve(this.config.musicDir));
      const requestedPath = resolve(root, music.relativePath);
      const relativePath = relative(root, requestedPath);
      const escapesRoot = relativePath === '..'
        || relativePath.startsWith(`..${sep}`)
        || isAbsolute(relativePath);
      if (!relativePath || escapesRoot) return null;
      const absolutePath = await realpath(requestedPath);
      const canonicalRelativePath = relative(root, absolutePath);
      if (canonicalRelativePath === '..'
          || canonicalRelativePath.startsWith(`..${sep}`)
          || isAbsolute(canonicalRelativePath)) {
        return null;
      }

      const info = await stat(absolutePath);
      const modifiedMs = Math.trunc(info.mtimeMs);
      if (!info.isFile()
          || info.size !== music.fileSize
          || modifiedMs !== music.modifiedMs
          || catalogVersionTag(music.relativePath, info.size, modifiedMs) !== music.versionTag) {
        throw new MediaChangedError();
      }
      const descriptor: MediaFileDescriptor = {
        fileName: basename(music.relativePath),
        fileSize: info.size,
        contentType: music.contentType,
        lastModified: info.mtime,
        etag: `"${music.versionTag}"`,
        versionTag: music.versionTag
      };
      this.fileStates.set(descriptor, { absolutePath, relativePath: music.relativePath, modifiedMs });
      return descriptor;
    } catch (error) {
      if (error instanceof MediaChangedError) throw error;
      return null;
    }
  }

  async open(
    descriptor: MediaFileDescriptor,
    range?: NormalizedByteRange
  ): Promise<ReadStream> {
    const state = this.fileStates.get(descriptor);
    if (!state) throw new MediaChangedError();

    try {
      const current = await stat(state.absolutePath);
      const modifiedMs = Math.trunc(current.mtimeMs);
      if (!current.isFile()
          || current.size !== descriptor.fileSize
          || modifiedMs !== state.modifiedMs
          || catalogVersionTag(state.relativePath, current.size, modifiedMs) !== descriptor.versionTag) {
        throw new MediaChangedError();
      }
    } catch (error) {
      if (error instanceof MediaChangedError) throw error;
      throw new MediaChangedError();
    }

    return range
      ? createReadStream(state.absolutePath, { start: range.start, end: range.end })
      : createReadStream(state.absolutePath);
  }
}
