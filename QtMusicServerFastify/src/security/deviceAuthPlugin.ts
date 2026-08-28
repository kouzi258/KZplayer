import fp from 'fastify-plugin';
import type { FastifyPluginAsync } from 'fastify';
import type { DeviceIdentity, DeviceRepository } from './deviceRepository.js';

declare module 'fastify' {
  interface FastifyRequest {
    deviceIdentity: DeviceIdentity | null;
  }

  interface FastifyContextConfig {
    publicConnectionRoute?: boolean;
  }
}

export function deviceAuthPlugin(repository: DeviceRepository): FastifyPluginAsync {
  return fp(async (app) => {
    app.decorateRequest('deviceIdentity', null);
    app.addHook('onRequest', async (request, reply) => {
      if (request.routeOptions.config.publicConnectionRoute === true) return;
      const authorization = request.headers.authorization ?? '';
      const match = /^Bearer\s+([^\s]+)$/i.exec(authorization);
      const identity = match
        ? await repository.authenticate(match[1], Date.now())
        : null;
      if (!identity) {
        return reply.code(401).send({
          code: 401,
          message: 'device authentication required',
          payload: {}
        });
      }
      request.deviceIdentity = identity;
    });
  }, { name: 'qtmusic-device-auth' });
}
