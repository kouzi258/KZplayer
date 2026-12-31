import { randomBytes, sign } from 'node:crypto';

/** @param {unknown} [body] Optional JSON request body. */
export function proof(privateKey, method, path, body = null) {
  const time = String(Date.now());
  const nonce = randomBytes(18).toString('base64url');
  const bytes = Buffer.from(JSON.stringify(['QtMusic.admin.1', time, nonce, method, path, body]));
  return { 'x-qtmusic-proof': [time, nonce, sign(null, bytes, privateKey).toString('base64url')].join('.') };
}
