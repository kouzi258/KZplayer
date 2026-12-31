import test from 'node:test';
import assert from 'node:assert/strict';
import { changedRows, insertBatch } from '../src/storage/mysql/mysqlBatch.js';

function recorder() {
  const calls: { sql: string; values: unknown[] }[] = [];
  const writer = {
    execute: async (sql: string, values: unknown[]) => {
      calls.push({ sql, values });
    }
  } as unknown as Parameters<typeof insertBatch>[0];
  return { calls, writer };
}

test('batched inserts preserve order, bind user data and split by row and byte limits', async () => {
  const { writer, calls } = recorder();
  const values = Array.from({ length: 401 }, (_, i) => "歌曲'" + i);
  await insertBatch(writer, 'INSERT INTO music(title)', values, (v) => [v]);
  assert.deepEqual(
    calls.map((c) => c.values.length),
    [200, 200, 1]
  );
  assert.deepEqual(
    calls.flatMap((c) => c.values),
    values
  );
  assert.ok(calls.every((c) => !c.sql.includes('歌曲')));
  await insertBatch(writer, 'INSERT INTO music(title)', ['音'.repeat(100000), '符'.repeat(100000)], (v) => [
    v
  ]);
  assert.equal(calls.length, 5);
  await insertBatch(writer, 'INSERT INTO music(title)', [], (v) => [v]);
  assert.equal(calls.length, 5);
});

test('delta writes skip untouched composite keys and replace only modified and deleted rows', async () => {
  const { writer, calls } = recorder();
  const before = [1, 2, 3].map((i) => ({ userId: 'a', musicId: String(i), position: i }));
  const after = [before[0], { ...before[1], position: 5 }, { ...before[2], userId: 'b' }];
  assert.deepEqual(
    await changedRows(writer, 'favorites', ['userId', 'musicId'], before, after),
    after.slice(1)
  );
  assert.deepEqual(calls, [
    { sql: 'DELETE FROM favorites WHERE (user_id,music_id) IN ((?,?),(?,?))', values: ['a', '2', 'a', '3'] }
  ]);
  assert.deepEqual(await changedRows(writer, 'favorites', ['userId', 'musicId'], after, after), []);
  assert.equal(calls.length, 1);
});
