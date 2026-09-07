import fp from 'fastify-plugin';
import type { FastifyPluginAsync } from 'fastify';
import type { DeviceIdentity, DeviceRepository } from './deviceRepository.js';
import type { SessionService } from '../modules/session/sessionService.js';
import type { RequestIdentity } from '../modules/session/sessionTypes.js';

declare module 'fastify' {
  interface FastifyRequest {
    requestIdentity: RequestIdentity | null;
    deviceIdentity: DeviceIdentity | null;
  }

  interface FastifyContextConfig {
    publicConnectionRoute?: boolean;
    sessionRefreshRoute?: boolean;
  }
}

export function bearerToken(authorization: string | undefined): string | null {
  return /^Bearer\s+([^\s]+)$/i.exec(authorization ?? '')?.[1] ?? null;
}

export function requestAuthPlugin(
  sessions: SessionService,
  devices: DeviceRepository
): FastifyPluginAsync {
  return fp(async (app) => {
    app.decorateRequest('requestIdentity', null);
    app.decorateRequest('deviceIdentity', null);
    app.addHook('onRequest', async (request, reply) => {
      const config = request.routeOptions.config;
      if (config.publicConnectionRoute === true || config.sessionRefreshRoute === true) return;
      const token = bearerToken(request.headers.authorization);
      if (token) {
        if (token.startsWith('ats_')) {
          const account = await sessions.authenticateAccess(token, Date.now());
          if (account) {
            request.requestIdentity = account;
            return;
          }
        }
        const device = await devices.authenticate(token, Date.now());
        if (device) {
          request.deviceIdentity = device;
          request.requestIdentity = { kind: 'device', deviceId: device.deviceId };
          return;
        }
      }
      return reply.code(401).send({
        code: 401,
        message: 'authentication required',
        payload: {}
      });
    });
  }, { name: 'qtmusic-request-auth' });
}
