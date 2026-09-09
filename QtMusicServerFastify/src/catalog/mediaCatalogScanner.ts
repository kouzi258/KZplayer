import { readdir, realpath, stat } from 'node:fs/promises';
import { extname, parse, relative, resolve, sep } from 'node:path';
import {
  catalogContentHash,
  catalogContentType,
  catalogMediaId,
  catalogVersionTag
} from './catalogIdentity.js';
import type { CatalogObservation } from './catalogTypes.js';

function normalizedRelativePath(root: string, absolutePath: string): string {
  return relative(root, absolutePath).split(sep).join('/');
}

function displayMetadata(relativePath: string): Pick<CatalogObservation, 'title' | 'artist' | 'album'> {
  const parsed = parse(relativePath);
  const separator = parsed.name.indexOf(' - ');
  const artist = separator > 0 ? parsed.name.slice(0, separator).trim() : '';
  const title = separator > 0 ? parsed.name.slice(separator + 3).trim() : parsed.name.trim();
  const parent = relativePath.includes('/')
    ? relativePath.slice(0, relativePath.lastIndexOf('/')).split('/').at(-1) ?? ''
    : '';
  return { title: title || 'Unknown track', artist, album: parent };
}

export class MediaCatalogScanner {
  constructor(private readonly musicDirectory: string) {}

  async scan(): Promise<CatalogObservation[]> {
    const root = await realpath(resolve(this.musicDirectory));
    const observations: CatalogObservation[] = [];
    await this.walk(root, root, observations);
    observations.sort((left, right) => left.relativePath.localeCompare(right.relativePath));
    return observations;
  }

  private async walk(
    root: string,
    directory: string,
    observations: CatalogObservation[]
  ): Promise<void> {
    const entries = await readdir(directory, { withFileTypes: true });
    entries.sort((left, right) => left.name.localeCompare(right.name));
    for (const entry of entries) {
      const absolutePath = resolve(directory, entry.name);
      if (entry.isDirectory()) {
        await this.walk(root, absolutePath, observations);
        continue;
      }
      if (!entry.isFile()) continue;
      const extension = extname(entry.name).toLowerCase();
      const contentType = catalogContentType(entry.name);
      if (!contentType) continue;

      const info = await stat(absolutePath);
      if (!info.isFile()) continue;
      const relativePath = normalizedRelativePath(root, absolutePath);
      const modifiedMs = Math.trunc(info.mtimeMs);
      const mediaId = catalogMediaId(relativePath);
      const versionTag = catalogVersionTag(relativePath, info.size, modifiedMs);
      const contentHash = await catalogContentHash(absolutePath);
      observations.push({
        mediaId,
        relativePath,
        ...displayMetadata(relativePath),
        durationMs: 0,
        fileSize: info.size,
        contentType,
        modifiedMs,
        lastModified: info.mtime.toISOString(),
        versionTag,
        contentHash,
        quality: extension.slice(1) || 'local'
      });
    }
  }
}
