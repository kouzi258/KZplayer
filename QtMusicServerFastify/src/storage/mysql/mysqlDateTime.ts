/**
 * MySQL `DATETIME(3)` columns accept `YYYY-MM-DD HH:MM:SS.mmm` and reject the
 * ISO 8601 form (`2026-09-16T02:57:10.453Z`). Handing an ISO string straight to
 * an INSERT fails with `ER_TRUNCATED_WRONG_VALUE` (errno 1292), and using one in
 * a `WHERE created_at >= ?` comparison silently matches nothing.
 *
 * The repositories therefore translate in both directions and keep ISO 8601 as
 * the contract they expose to services, so the MySQL and JSON backed
 * implementations of the same repository stay interchangeable:
 *
 *   service (ISO) --mysqlDateTime--> MySQL DATETIME(3)
 *   service (ISO) <--isoFromMysqlDateTime-- MySQL DATETIME(3)
 *
 * The pool sets `dateStrings: true`, so timestamps arrive as strings rather than
 * as `Date` objects.
 */

export function mysqlDateTime(value: Date | string | number): string {
  const iso = value instanceof Date
    ? value.toISOString()
    : typeof value === 'number'
      ? new Date(value).toISOString()
      : value;
  // Already-normalised input passes through unchanged: the slice keeps exactly
  // 23 characters, which is the width of the format it produces.
  return iso.replace('T', ' ').replace('Z', '').slice(0, 23);
}

export function isoFromMysqlDateTime(value: string): string {
  const trimmed = value.trim();
  if (!trimmed || trimmed.includes('T')) return trimmed;
  // DATETIME carries no zone; everything written here is UTC, so re-attach it.
  return `${trimmed.replace(' ', 'T')}Z`;
}
