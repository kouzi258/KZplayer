import { createReadStream } from 'node:fs';
import { createHash } from 'node:crypto';
import { extname } from 'node:path';
import { sha256 } from '../core/ids.js';

const contentTypes = new Map<string, string>([
  ['.aac', 'audio/aac'],
  ['.flac', 'audio/flac'],
  ['.m4a', 'audio/mp4'],
  ['.mp3', 'audio/mpeg'],
  ['.mpga', 'audio/mpeg'],
  ['.ogg', 'audio/ogg'],
  ['.opus', 'audio/opus'],
  ['.wav', 'audio/wav'],
  ['.wma', 'audio/x-ms-wma']
]);

export function catalogContentType(path: string): string | null {
  return contentTypes.get(extname(path).toLowerCase()) ?? null;
}

export function catalogMediaId(relativePath: string): string {
  return sha256(`qtmusic-catalog-id-v1\0${relativePath}`).slice(0, 32);
}

export function catalogVersionTag(
  relativePath: string,
  fileSize: number,
  modifiedMs: number,
  contentHash: string
): string {
  return sha256(
    `qtmusic-catalog-version-v2\0${relativePath}\0${fileSize}\0${modifiedMs}\0${contentHash}`
  );
}

export async function catalogContentHash(path: string): Promise<string> {
  const hash = createHash('sha256');
  for await (const chunk of createReadStream(path)) hash.update(chunk as Buffer);
  return hash.digest('hex');
}
