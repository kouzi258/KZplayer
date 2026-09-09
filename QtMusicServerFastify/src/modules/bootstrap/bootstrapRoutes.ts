import { Type } from '@sinclair/typebox';
import type { FastifyPluginAsync } from 'fastify';
import type { BootstrapService } from './bootstrapService.js';

const ownerBody = Type.Object({
  code: Type.String({ minLength: 8, maxLength: 128 }),
  username: Type.String({ minLength: 3, maxLength: 128 }),
  password: Type.String({ minLength: 10, maxLength: 1024 }),
  displayName: Type.Optional(Type.String({ maxLength: 128 }))
});

export function bootstrapRoutes(service: BootstrapService): FastifyPluginAsync {
  return async (app) => {
    app.get('/v1/bootstrap/status', {
      config: { publicConnectionRoute: true }
    }, async () => ({ code: 0, message: 'ok', payload: await service.status() }));

    app.post('/v1/bootstrap/owner', {
      config: { publicConnectionRoute: true },
      schema: { body: ownerBody }
    }, async (request, reply) => {
      try {
        const result = await service.createOwner(request.body as {
          code: string; username: string; password: string; displayName?: string;
        });
        if (result.kind === 'created') {
          return { code: 0, message: 'ok', payload: { initialized: true, userId: result.userId } };
        }
        if (result.kind === 'rate-limited') {
          return reply.code(429).send({ code: 429, message: 'bootstrap temporarily rate limited',
            payload: { retryAfterMs: result.retryAfterMs } });
        }
        return reply.code(result.kind === 'initialized' ? 409 : 401).send({
          code: result.kind === 'initialized' ? 409 : 401,
          message: result.kind === 'initialized' ? 'server already initialized' : 'invalid bootstrap code',
          payload: {}
        });
      } catch (error) {
        return reply.code(400).send({ code: 400,
          message: error instanceof Error ? error.message : 'invalid bootstrap request', payload: {} });
      }
    });
  };
}
