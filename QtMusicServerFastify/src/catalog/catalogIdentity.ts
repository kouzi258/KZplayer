import { extname } from 'node:path';
import { sha256 } from '../core/ids.js';

const contentTypes = new Map<string, string>([
  ['.aac', 'audio/aac'],
  ['.flac', 'audio/flac'],
  ['.m4a', 'audio/mp4'],
  ['.mp3', 'audio/mpeg'],
  ['.mpga', 'audio/mpeg'],
  ['.ogg', 'audio/ogg'],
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
  modifiedMs: number
): string {
  return sha256(
    `qtmusic-catalog-version-v1\0${relativePath}\0${fileSize}\0${modifiedMs}`
  );
}
