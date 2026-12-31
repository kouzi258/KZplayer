import { readdir, realpath, lstat } from 'node:fs/promises';
import { extname, parse, relative, resolve, sep } from 'node:path';
import {
  catalogContentHash,
  catalogContentType,
  catalogMediaId,
  catalogVersionTag
} from './catalogIdentity.js';
import type { BigIntStats } from 'node:fs';
import type { CatalogDelta, CatalogObservation, ScanProgress } from './catalogTypes.js';

function normalizedRelativePath(root: string, absolutePath: string): string {
  return relative(root, absolutePath).split(sep).join('/');
}

function displayMetadata(relativePath: string): Pick<CatalogObservation, 'title' | 'artist' | 'album'> {
  const parsed = parse(relativePath);
  const separator = parsed.name.indexOf(' - ');
  const artist = separator > 0 ? parsed.name.slice(0, separator).trim() : '';
  const title = separator > 0 ? parsed.name.slice(separator + 3).trim() : parsed.name.trim();
  const parent = relativePath.includes('/')
    ? (relativePath.slice(0, relativePath.lastIndexOf('/')).split('/').at(-1) ?? '')
    : '';
  return { title: title || 'Unknown track', artist, album: parent };
}

// ctime and file identity catch replacements that preserve size and mtime.
function stamp(info: BigIntStats): string {
  return [2, info.dev, info.ino, info.birthtimeNs, info.ctimeNs, info.mtimeNs, info.size].join('/');
}

export class MediaCatalogScanner {
  constructor(private readonly musicDirectory: string) {}

  async scan(): Promise<CatalogObservation[]> {
    const result = await this.delta(new Map(), { inspected: 0, hashed: 0, reused: 0 });
    return result.observations.sort((a, b) => a.relativePath.localeCompare(b.relativePath));
  }

  async delta(previous: Map<string, string>, progress: ScanProgress, full = false): Promise<CatalogDelta> {
    const root = await realpath(resolve(this.musicDirectory));
    const observations: CatalogObservation[] = [];
    const stamps = new Map<string, string>();
    const inspect = async (absolutePath: string) => {
      const relativePath = normalizedRelativePath(root, absolutePath);
      const mediaId = catalogMediaId(relativePath);
      const info = await lstat(absolutePath, { bigint: true });
      if (!info.isFile()) throw new Error('File type changed during scan');
      const key = stamp(info);
      const cached = previous.get(mediaId);
      previous.delete(mediaId);
      progress.inspected++;
      if (!full && cached === key) {
        progress.reused++;
        return;
      }
      const contentHash = await catalogContentHash(absolutePath);
      const end = await lstat(absolutePath, { bigint: true });
      if (!end.isFile() || stamp(end) !== key) throw new Error('Audio changed during scan, retry later');
      progress.hashed++;
      const fileSize = Number(info.size);
      const modifiedMs = Number(info.mtimeMs);
      observations.push({
        mediaId,
        relativePath,
        ...displayMetadata(relativePath),
        durationMs: 0,
        fileSize,
        contentType: catalogContentType(relativePath)!,
        modifiedMs,
        lastModified: new Date(modifiedMs).toISOString(),
        versionTag: catalogVersionTag(relativePath, fileSize, modifiedMs, contentHash),
        contentHash,
        quality: extname(relativePath).slice(1).toLowerCase()
      });
      if (cached !== key) stamps.set(mediaId, key);
    };
    const directories = [root];
    while (directories.length) {
      const directory = directories.pop()!;
      const files: string[] = [];
      for (const entry of await readdir(directory, { withFileTypes: true })) {
        if (entry.isDirectory()) directories.push(resolve(directory, entry.name));
        else if (entry.isFile() && catalogContentType(entry.name)) files.push(resolve(directory, entry.name));
      }
      // Bound outstanding file handles and disk traffic even in a flat 100k-track folder.
      let next = 0;
      let failure: unknown;
      await Promise.all(
        Array.from({ length: Math.min(4, files.length) }, async () => {
          while (!failure && next < files.length) {
            try {
              await inspect(files[next++]);
            } catch (error) {
              failure = error;
            }
          }
        })
      );
      if (failure) throw failure;
    }
    return { observations, stamps, removed: [...previous.keys()] };
  }
}
