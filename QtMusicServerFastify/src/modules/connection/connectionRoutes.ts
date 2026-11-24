import { Type } from '@sinclair/typebox';
import type { FastifyPluginAsync } from 'fastify';
import { ok } from '../../core/envelope.js';
import { PairingError } from '../../security/pairingService.js';
import { accountRegistrationPolicy } from '../accounts/accountCreationService.js';

const pairBody = Type.Object({
  code: Type.String({ minLength: 6, maxLength: 6, pattern: '^[0-9]{6}$' }),
  deviceId: Type.String({ minLength: 1, maxLength: 128 }),
  displayName: Type.String({ minLength: 1, maxLength: 128 }),
  protocolVersion: Type.Integer({ minimum: 1 })
});

export const connectionRoutes: FastifyPluginAsync = async (app) => {
  app.get('/connection/info', {
    config: { publicConnectionRoute: true }
  }, async () => ok({
    serverId: app.qt.identity.serverId,
    displayName: app.qt.identity.displayName,
    protocolVersion: app.qt.config.protocolVersion,
    tlsRequired: true,
    certificateFingerprint: app.qt.identity.fingerprintSha256,
    accountRegistration: accountRegistrationPolicy,
    musicVideos: { catalogPath: '/catalog/mvs', authenticated: true, rangeSupported: true }
  }));

  app.post('/connection/pair', {
    config: { publicConnectionRoute: true },
    schema: { body: pairBody }
  }, async (request, reply) => {
    const body = request.body as {
      code: string;
      deviceId: string;
      displayName: string;
      protocolVersion: number;
    };
    try {
      const result = await app.qt.pairing.claim({
        ...body,
        remoteAddress: request.ip
      });
      return ok(result);
    } catch (error) {
      if (!(error instanceof PairingError)) throw error;
      const status = error.code === 'rate_limited'
        ? 429
        : error.code === 'protocol_mismatch'
          ? 426
          : error.code === 'invalid_device'
            ? 400
            : 409;
      return reply.code(status).send({
        code: status,
        message: error.message,
        payload: {}
      });
    }
  });
};
