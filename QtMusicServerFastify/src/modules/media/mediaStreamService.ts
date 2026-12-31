import { createReadStream, type ReadStream } from 'node:fs';
import { stat } from 'node:fs/promises';
import type { MediaCatalog } from '../../catalog/mediaCatalog.js';
import { catalogVersionTag } from '../../catalog/catalogIdentity.js';
import type { AppConfig } from '../../core/config.js';
import type { NormalizedByteRange } from './byteRangeParser.js';
import { CatalogMediaFileLocator, MediaChangedError } from './catalogMediaFileLocator.js';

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
  contentHash: string;
}

export { MediaChangedError } from './catalogMediaFileLocator.js';

export class MediaStreamService {
  private readonly fileStates = new WeakMap<MediaFileDescriptor, MediaFileState>();
  private readonly locator: CatalogMediaFileLocator;

  constructor(catalog: MediaCatalog, config: AppConfig) {
    this.locator = new CatalogMediaFileLocator(catalog, config);
  }

  async describe(musicId: string): Promise<MediaFileDescriptor | null> {
    const music = await this.locator.locate(musicId);
    if (!music) return null;
    try {
      const descriptor: MediaFileDescriptor = {
        fileName: music.fileName,
        fileSize: music.fileSize,
        contentType: music.contentType,
        lastModified: music.lastModified,
        etag: `"${music.versionTag}"`,
        versionTag: music.versionTag
      };
      this.fileStates.set(descriptor, {
        absolutePath: music.absolutePath,
        relativePath: music.relativePath,
        contentHash: music.contentHash,
        modifiedMs: music.modifiedMs
      });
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
          || catalogVersionTag(state.relativePath, current.size, modifiedMs, state.contentHash) !== descriptor.versionTag) {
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
