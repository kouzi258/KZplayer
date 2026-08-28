export interface NormalizedByteRange {
  start: number;
  end: number;
  length: number;
}

export type ByteRangeResult =
  | { kind: 'none' }
  | { kind: 'single'; range: NormalizedByteRange }
  | { kind: 'multiple' }
  | { kind: 'invalid' }
  | { kind: 'unsatisfiable' };

const rangeTokenPattern = /^(\d*)-(\d*)$/;

function isValidInteger(value: string): boolean {
  if (!/^\d+$/.test(value)) return false;
  const parsed = Number(value);
  return Number.isSafeInteger(parsed) && parsed >= 0;
}

function isSyntacticallyValidToken(token: string): boolean {
  const match = rangeTokenPattern.exec(token.trim());
  if (!match) return false;
  const startText = match[1] ?? '';
  const endText = match[2] ?? '';
  if (!startText && !endText) return false;
  return (!startText || isValidInteger(startText))
    && (!endText || isValidInteger(endText));
}

export function parseByteRange(header: string | undefined, resourceSize: number): ByteRangeResult {
  if (header === undefined) return { kind: 'none' };
  if (!Number.isSafeInteger(resourceSize) || resourceSize < 0) return { kind: 'invalid' };

  const trimmed = header.trim();
  const separatorIndex = trimmed.indexOf('=');
  if (separatorIndex <= 0) return { kind: 'invalid' };

  const unit = trimmed.slice(0, separatorIndex).trim().toLowerCase();
  const value = trimmed.slice(separatorIndex + 1).trim();
  if (unit !== 'bytes' || !value) return { kind: 'invalid' };

  const tokens = value.split(',').map((token) => token.trim());
  if (tokens.length > 1) {
    return tokens.every(isSyntacticallyValidToken)
      ? { kind: 'multiple' }
      : { kind: 'invalid' };
  }

  const match = rangeTokenPattern.exec(tokens[0] ?? '');
  if (!match) return { kind: 'invalid' };

  const startText = match[1] ?? '';
  const endText = match[2] ?? '';
  if (!startText && !endText) return { kind: 'invalid' };
  if ((startText && !isValidInteger(startText))
      || (endText && !isValidInteger(endText))) {
    return { kind: 'invalid' };
  }
  if (resourceSize === 0) return { kind: 'unsatisfiable' };

  if (!startText) {
    const suffixLength = Number(endText);
    if (suffixLength <= 0) return { kind: 'invalid' };
    const length = Math.min(suffixLength, resourceSize);
    const start = resourceSize - length;
    return {
      kind: 'single',
      range: { start, end: resourceSize - 1, length }
    };
  }

  const start = Number(startText);
  if (start >= resourceSize) return { kind: 'unsatisfiable' };

  if (!endText) {
    const end = resourceSize - 1;
    return {
      kind: 'single',
      range: { start, end, length: end - start + 1 }
    };
  }

  const requestedEnd = Number(endText);
  if (requestedEnd < start) return { kind: 'invalid' };
  const end = Math.min(requestedEnd, resourceSize - 1);
  return {
    kind: 'single',
    range: { start, end, length: end - start + 1 }
  };
}
