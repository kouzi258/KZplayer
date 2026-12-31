import { createPublicKey, verify, type KeyObject } from 'node:crypto';
import { readFileSync } from 'node:fs';
import type { FastifyRequest } from 'fastify';

export function registeredDevice(): KeyObject {
  const encoded =
    process.env.QTMUSIC_ADMIN_PUBLIC_KEY ||
    readFileSync(new URL('../../deployment/admin-device.pub', import.meta.url), 'ascii').trim();
  const key = createPublicKey({ key: Buffer.from(encoded, 'base64'), format: 'der', type: 'spki' });
  if (key.asymmetricKeyType !== 'ed25519') throw Error('Invalid QtMusic admin public key');
  return key;
}

export function isLocalRequest(req: FastifyRequest) {
  const h = req.headers;
  const loopback = (ip: string | undefined) =>
    ip === '127.0.0.1' || ip === '::1' || ip === '::ffff:127.0.0.1';
  return (
    loopback(req.socket.remoteAddress) &&
    (!req.socket.localAddress || loopback(req.socket.localAddress)) &&
    /^(?:127\.0\.0\.1|localhost|\[::1\])(?::\d{1,5})?$/.test(h.host ?? '') &&
    !Object.keys(h).some((k) => k === 'forwarded' || k === 'x-real-ip' || k.startsWith('x-forwarded-')) &&
    (!h.origin || h.origin === req.protocol + '://' + h.host) &&
    (!h['sec-fetch-site'] || ['none', 'same-origin'].includes(String(h['sec-fetch-site'])))
  );
}

export function verifier(key: KeyObject) {
  const used = new Map<string, number>();
  return (req: FastifyRequest) => {
    const proof = req.headers['x-qtmusic-proof'];
    if (typeof proof !== 'string' || !/^\d{13}\.[\w-]{24}\.[\w-]{86}$/.test(proof)) return false;
    const [time, nonce, signature] = proof.split('.');
    const now = Date.now();
    if (Math.abs(now - Number(time)) > 60000 || used.has(nonce)) return false;
    const bytes = Buffer.from(
      JSON.stringify(['QtMusic.admin.1', time, nonce, req.method, req.url, req.body ?? null])
    );
    if (!verify(null, bytes, key, Buffer.from(signature, 'base64url'))) return false;
    for (const [n, expires] of used) {
      if (expires >= now) break;
      used.delete(n);
    }
    used.set(nonce, now + 120000);
    return true;
  };
}
