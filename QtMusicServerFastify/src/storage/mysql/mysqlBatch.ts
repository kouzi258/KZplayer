import type { PoolConnection } from 'mysql2/promise';

type Value = string | number | null;
type Writer = Pick<PoolConnection, 'execute'>;

// Only static SQL prefixes and column names supplied by repositories are allowed.
export async function insertBatch<T>(
  connection: Writer,
  prefix: string,
  rows: readonly T[],
  project: (row: T) => Value[]
): Promise<void> {
  let count = 0,
    size = 0,
    tuple = '';
  let parameters: Value[] = [];
  const flush = async () => {
    if (!count) return;
    await connection.execute(prefix + ' VALUES ' + Array(count).fill(tuple).join(','), parameters);
    parameters = [];
    size = count = 0;
  };
  for (const row of rows) {
    const values = project(row);
    if (!tuple) tuple = '(' + values.map(() => '?').join(',') + ')';
    const bytes = values.reduce<number>(
      (n, value) => n + (typeof value === 'string' ? Buffer.byteLength(value) + 8 : 12),
      0
    );
    if (count >= 200 || size + bytes > 512 * 1024) await flush();
    parameters.push(...values);
    size += bytes;
    count++;
  }
  await flush();
}

export async function changedRows<T extends object>(
  connection: Writer,
  table: string,
  keys: (keyof T & string)[],
  before: readonly T[],
  after: readonly T[]
): Promise<T[]> {
  const pk = (item: T) => keys.map((key) => String(item[key]));
  const remaining = new Map(before.map((item) => [JSON.stringify(pk(item)), item]));
  const writes: T[] = [];
  for (const item of after) {
    const key = JSON.stringify(pk(item));
    const old = remaining.get(key);
    if (old && JSON.stringify(old) === JSON.stringify(item)) remaining.delete(key);
    else writes.push(item);
  }
  const columns = keys.map((k) => k.replace(/[A-Z]/g, (c) => '_' + c.toLowerCase())).join(',');
  const tuple = '(' + keys.map(() => '?').join(',') + ')';
  const deleted = [...remaining.values()];
  for (let i = 0; i < deleted.length; i += 200) {
    const page = deleted.slice(i, i + 200);
    await connection.execute(
      'DELETE FROM ' +
        table +
        ' WHERE (' +
        columns +
        ') IN (' +
        Array(page.length).fill(tuple).join(',') +
        ')',
      page.flatMap(pk)
    );
  }
  return writes;
}
