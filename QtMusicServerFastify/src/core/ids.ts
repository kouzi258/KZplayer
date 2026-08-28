import { createHash, randomUUID } from 'node:crypto';

export function id(prefix = ''): string {
  return `${prefix}${randomUUID().replaceAll('-', '')}`;
}

export function stableId(text: string): string {
  return createHash('sha1').update(text).digest('hex').slice(0, 16);
}

export function sha256(text: string): string {
  return createHash('sha256').update(text).digest('hex');
}
