export interface ApiEnvelope<T> {
  code: number;
  message: string;
  payload: T;
}

export function ok<T extends object>(payload: T, message = 'ok'): ApiEnvelope<T> {
  return { code: 0, message, payload };
}

export function wsResult<T extends object>(
  request: Record<string, unknown>,
  type: string,
  payload: T,
  code = 0,
  message = 'ok'
) {
  return {
    type,
    request_id: String(request.request_id ?? ''),
    code,
    message,
    payload
  };
}
