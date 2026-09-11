import assert from 'node:assert/strict';
import test from 'node:test';
import {
  MAX_PRIMARY_TAGS,
  TagDomainError,
  normalizeTagTitle
} from '../src/modules/tags/tagTypes.js';

test('tag titles use NFKC, collapsed spaces, and lowercase identity', () => {
  assert.deepEqual(normalizeTagTitle('  Ｅlectronic   Pop  '), {
    title: 'Electronic Pop',
    normalizedTitle: 'electronic pop'
  });
  assert.equal(MAX_PRIMARY_TAGS, 3);
});

test('tag titles reject empty and overlong values', () => {
  assert.throws(
    () => normalizeTagTitle('  '),
    (error) => error instanceof TagDomainError && error.code === 'invalid_tag_title'
  );
  assert.throws(() => normalizeTagTitle('x'.repeat(129)), TagDomainError);
});
