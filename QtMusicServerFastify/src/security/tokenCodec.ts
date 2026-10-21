import { createHash, randomBytes } from 'node:crypto';

export interface IssuedOpaqueToken {
  token: string;
  digest: string;
}

const tokenPrefixPattern = /^[A-Za-z][A-Za-z0-9_-]{0,15}$/;

export function tokenDigest(token: string): string {
  return createHash('sha256').update(token, 'utf8').digest('hex');
}

export function issueOpaqueToken(prefix: string): IssuedOpaqueToken {
  if (!tokenPrefixPattern.test(prefix)) {
    throw new Error('Token prefix must be a short identifier');
  }

  const token = `${prefix}${randomBytes(32).toString('base64url')}`;
  return { token, digest: tokenDigest(token) };
}
