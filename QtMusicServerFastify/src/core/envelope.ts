export interface ApiEnvelope<T> {
  code: number;
  message: string;
  payload: T;
}

export function ok<T extends object>(payload: T, message = 'ok'): ApiEnvelope<T> {
  return { code: 0, message, payload };
}
