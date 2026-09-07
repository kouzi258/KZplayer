import assert from 'node:assert/strict';
import test from 'node:test';
import {
  hashPassword,
  verifyPassword
} from '../src/security/passwordHasher.js';
import {
  issueOpaqueToken,
  tokenDigest
} from '../src/security/tokenCodec.js';

test('password hashes are salted and verifiable', async () => {
  const password = 'correct horse battery staple';
  const first = await hashPassword(password);
  const second = await hashPassword(password);

  assert.notEqual(first, second);
  assert.match(first, /^\$argon2id\$/);
  assert.equal(await verifyPassword(first, password), true);
  assert.equal(await verifyPassword(first, 'wrong'), false);
});

test('blank passwords are rejected before hashing', async () => {
  await assert.rejects(hashPassword('   '), /password must not be blank/i);
});

test('opaque tokens expose only a stable digest for persistence', () => {
  const issued = issueOpaqueToken('ats_');

  assert.match(issued.token, /^ats_[A-Za-z0-9_-]{40,}$/);
  assert.match(issued.digest, /^[a-f0-9]{64}$/);
  assert.equal(issued.digest, tokenDigest(issued.token));
  assert.equal(issued.digest.includes(issued.token), false);
});

test('opaque token prefixes must be short identifiers', () => {
  assert.throws(() => issueOpaqueToken(''), /prefix/i);
  assert.throws(() => issueOpaqueToken('contains space'), /prefix/i);
});
