import type { FastifyPluginAsync } from 'fastify';
import { ok } from '../../core/envelope.js';

export const adminRoutes: FastifyPluginAsync = async (app) => {
  app.get('/v1/admin/status', async (request, reply) => {
    const identity = request.requestIdentity;
    if (identity?.kind !== 'account'
        || !identity.roles.some((role) => role === 'owner' || role === 'admin')) {
      return reply.code(403).send({ code: 403, message: 'administrator role required', payload: {} });
    }
    return ok({ initialized: (await app.qt.bootstrap?.status())?.initialized ?? true,
      roles: identity.roles });
  });
};
