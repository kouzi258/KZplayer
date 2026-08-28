import assert from 'node:assert/strict';
import type { FastifyInstance } from 'fastify';
import type { PairingService } from '../src/security/pairingService.js';

export async function pairTestDevice(
  app: FastifyInstance,
  pairing: PairingService,
  deviceId = 'test-device'
): Promise<string> {
  const { code } = pairing.issueCode();
  const response = await app.inject({
    method: 'POST',
    url: '/connection/pair',
    payload: {
      code,
      deviceId,
      displayName: 'Automated Tests',
      protocolVersion: 1
    }
  });
  assert.equal(response.statusCode, 200);
  const token = response.json().payload.token as string;
  assert.ok(token);
  return `Bearer ${token}`;
}
