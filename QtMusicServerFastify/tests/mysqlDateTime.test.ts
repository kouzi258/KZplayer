import assert from 'node:assert/strict';
import test from 'node:test';
import {
  isoFromMysqlDateTime,
  mysqlDateTime
} from '../src/storage/mysql/mysqlDateTime.js';

// Regression guard for UPLOAD-001: the upload intake path passed
// `Date#toISOString()` straight into a DATETIME(3) column, so MySQL rejected
// every insert with ER_TRUNCATED_WRONG_VALUE and the client only ever saw Qt's
// "Unable to write". These tests pin the wire format in both directions.

test('normalises every accepted input kind into MySQL DATETIME(3)', () => {
  const date = new Date('2026-09-16T02:57:10.453Z');
  assert.equal(mysqlDateTime(date), '2026-09-16 02:57:10.453');
  assert.equal(mysqlDateTime('2026-09-16T02:57:10.453Z'), '2026-09-16 02:57:10.453');
  assert.equal(mysqlDateTime(date.getTime()), '2026-09-16 02:57:10.453');
});

test('never emits the separators a DATETIME column rejects', () => {
  const inputs = [
    new Date('2026-09-16T02:57:10.453Z'),
    '2026-09-16T02:57:10.453Z',
    Date.UTC(2026, 8, 16, 2, 57, 10, 453)
  ];
  for (const input of inputs) {
    const formatted = mysqlDateTime(input);
    assert.doesNotMatch(formatted, /[TZ]/, `${String(input)} leaked an ISO separator`);
    assert.match(formatted, /^\d{4}-\d{2}-\d{2} \d{2}:\d{2}:\d{2}\.\d{3}$/);
  }
});

test('is idempotent for values that are already normalised', () => {
  const formatted = '2026-09-16 02:57:10.453';
  assert.equal(mysqlDateTime(formatted), formatted);
  assert.equal(isoFromMysqlDateTime(isoFromMysqlDateTime('2026-09-16 02:57:10.453')),
    '2026-09-16T02:57:10.453Z');
});

test('round-trips through the storage layer without changing the ISO contract', () => {
  const iso = '2026-09-16T02:57:10.453Z';
  assert.equal(isoFromMysqlDateTime(mysqlDateTime(iso)), iso);
});

test('passes empty values through instead of inventing a timestamp', () => {
  assert.equal(isoFromMysqlDateTime(''), '');
  assert.equal(isoFromMysqlDateTime('   '), '');
});
