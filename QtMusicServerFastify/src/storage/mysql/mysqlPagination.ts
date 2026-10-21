/**
 * `LIMIT ?` / `OFFSET ?` cannot be bound with a JavaScript number on MySQL
 * 8.0.22 and newer.
 *
 * mysql2 serialises *every* JavaScript number as MySQL `DOUBLE`
 * (`mysql2/lib/packets/encode_parameter.js`, `case 'number': type =
 * Types.DOUBLE`). The server only accepts an integer type in a `LIMIT`/`OFFSET`
 * clause, so it answers with `ER_WRONG_ARGUMENTS` (errno 1210,
 * "Incorrect arguments to mysqld_stmt_execute"). The same value bound as a
 * string works: mysql2 sends `VAR_STRING` and MySQL parses it into the integer
 * the clause expects.
 *
 * It is the pagination clause specifically that is type-sensitive — a number
 * compared against an integer column elsewhere in the same statement is fine.
 * Bind every `LIMIT`/`OFFSET` placeholder through this helper so the wire type
 * stays a string.
 */
export function mysqlLimit(value: number): string {
  const normalized = Number.isFinite(value) ? Math.trunc(value) : 0;
  return String(Math.max(normalized, 0));
}
