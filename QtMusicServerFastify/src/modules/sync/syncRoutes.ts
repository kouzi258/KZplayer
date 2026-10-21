import { Type } from '@sinclair/typebox';
import type { FastifyPluginAsync, FastifyReply } from 'fastify';
import { ok } from '../../core/envelope.js';
import type { UserMutation } from './syncTypes.js';

const querySchema = Type.Object({
  cursor: Type.Optional(Type.Integer({ minimum: 0, default: 0 })),
  limit: Type.Optional(Type.Integer({ minimum: 1, maximum: 500, default: 200 }))
});

const mutationBase = {
  mutationId: Type.String({ minLength: 1, maxLength: 128 }),
  operation: Type.Literal('set'),
  entityId: Type.String({ minLength: 1, maxLength: 256 }),
  baseRevision: Type.Integer({ minimum: 0 })
};

const mutationSchema = Type.Union([
  Type.Object({ ...mutationBase, entity: Type.Literal('favorite'),
    payload: Type.Object({ liked: Type.Boolean() }) }),
  Type.Object({ ...mutationBase, entity: Type.Literal('playlist'),
    payload: Type.Object({
      title: Type.String({ maxLength: 255 }),
      coverUrl: Type.Optional(Type.String({ maxLength: 1024 })),
      description: Type.Optional(Type.String({ maxLength: 4096 })),
      deleted: Type.Optional(Type.Boolean())
    }) }),
  Type.Object({ ...mutationBase, entity: Type.Literal('playlistItem'),
    payload: Type.Object({
      playlistId: Type.String({ minLength: 1, maxLength: 256 }),
      mediaId: Type.String({ minLength: 1, maxLength: 256 }),
      position: Type.Integer(),
      deleted: Type.Optional(Type.Boolean())
    }) }),
  Type.Object({ ...mutationBase, entity: Type.Literal('history'),
    payload: Type.Object({
      mediaId: Type.String({ minLength: 1, maxLength: 256 }),
      playedAtMs: Type.Integer({ minimum: 0 }),
      positionMs: Type.Optional(Type.Integer({ minimum: 0 }))
    }) }),
  Type.Object({ ...mutationBase, entity: Type.Literal('inboxState'),
    payload: Type.Object({
      readAtMs: Type.Union([Type.Null(), Type.Integer({ minimum: 0 })]),
      archivedAtMs: Type.Union([Type.Null(), Type.Integer({ minimum: 0 })]),
      deletedAtMs: Type.Union([Type.Null(), Type.Integer({ minimum: 0 })])
    }) })
]);

const mutationsSchema = Type.Object({
  mutations: Type.Array(mutationSchema, { minItems: 1, maxItems: 100 })
}, { additionalProperties: true });

function accountId(request: { requestIdentity: unknown }, reply: FastifyReply): string | null {
  const identity = request.requestIdentity as { kind?: string; userId?: string } | null;
  if (identity?.kind === 'account' && identity.userId) return identity.userId;
  reply.code(403).send({ code: 403, message: 'account session required', payload: {} });
  return null;
}

export const syncRoutes: FastifyPluginAsync = async (app) => {
  app.get('/v1/sync/bootstrap', async (request, reply) => {
    const userId = accountId(request, reply);
    if (!userId) return reply;
    return ok(await app.qt.userSync.bootstrap(userId));
  });

  app.get('/v1/sync/changes', { schema: { querystring: querySchema } }, async (request, reply) => {
    const userId = accountId(request, reply);
    if (!userId) return reply;
    const query = request.query as { cursor?: number; limit?: number };
    return ok(await app.qt.userSync.changes(userId, query.cursor ?? 0, query.limit ?? 200));
  });

  app.post('/v1/sync/mutations', { schema: { body: mutationsSchema } }, async (request, reply) => {
    const userId = accountId(request, reply);
    if (!userId) return reply;
    const body = request.body as { mutations: UserMutation[] };
    return ok({ results: await app.qt.userSync.mutate(userId, body.mutations) });
  });
};
