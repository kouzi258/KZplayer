import assert from 'node:assert/strict';
import test from 'node:test';
import { parseByteRange } from '../src/modules/media/byteRangeParser.js';

test('returns none when Range is absent', () => {
  assert.deepEqual(parseByteRange(undefined, 1000), { kind: 'none' });
});

test('normalizes closed, open-ended, and suffix ranges', () => {
  assert.deepEqual(parseByteRange('bytes=100-299', 1000), {
    kind: 'single',
    range: { start: 100, end: 299, length: 200 }
  });
  assert.deepEqual(parseByteRange('bytes=500-', 1000), {
    kind: 'single',
    range: { start: 500, end: 999, length: 500 }
  });
  assert.deepEqual(parseByteRange('bytes=-250', 1000), {
    kind: 'single',
    range: { start: 750, end: 999, length: 250 }
  });
});

test('clamps oversized end and suffix values', () => {
  assert.deepEqual(parseByteRange('bytes=900-1200', 1000), {
    kind: 'single',
    range: { start: 900, end: 999, length: 100 }
  });
  assert.deepEqual(parseByteRange('bytes=-1200', 1000), {
    kind: 'single',
    range: { start: 0, end: 999, length: 1000 }
  });
});

test('distinguishes invalid, unsatisfiable, and multiple ranges', () => {
  assert.deepEqual(parseByteRange('items=0-1', 1000), { kind: 'invalid' });
  assert.deepEqual(parseByteRange('bytes=9-3', 1000), { kind: 'invalid' });
  assert.deepEqual(parseByteRange('bytes=-0', 1000), { kind: 'invalid' });
  assert.deepEqual(parseByteRange('bytes=1000-', 1000), { kind: 'unsatisfiable' });
  assert.deepEqual(parseByteRange('bytes=0-1', 0), { kind: 'unsatisfiable' });
  assert.deepEqual(parseByteRange('bytes=0-99,200-299', 1000), { kind: 'multiple' });
});
