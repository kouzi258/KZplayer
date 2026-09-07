import type { FastifyPluginAsync, FastifyReply } from 'fastify';
import { Type } from '@sinclair/typebox';
import { ok } from '../../core/envelope.js';
import { InboxService } from './inboxService.js';

function accountId(request: { requestIdentity: unknown }, reply: FastifyReply): string | null {
  const identity = request.requestIdentity as { kind?: string; userId?: string } | null;
  if (identity?.kind === 'account' && identity.userId) return identity.userId;
  reply.code(403).send({ code: 403, message: 'account session required', payload: {} });
  return null;
}

const stateBody = Type.Object({
  mutationId: Type.String({ minLength: 1, maxLength: 128 }),
  baseRevision: Type.Integer({ minimum: 0 })
});

export const inboxRoutes: FastifyPluginAsync = async (app) => {
  const inbox = new InboxService(app.qt.store);

  app.get('/v1/inbox', {
    schema: { querystring: Type.Object({
      limit: Type.Optional(Type.Integer({ minimum: 1, maximum: 200, default: 20 })),
      user_id: Type.Optional(Type.String())
    }) }
  }, async (request, reply) => {
    const userId = accountId(request, reply);
    if (!userId) return reply;
    const query = request.query as { limit?: number };
    const [messages, snapshot] = await Promise.all([
      inbox.pull(userId, query.limit ?? 20),
      app.qt.userSync.bootstrap(userId)
    ]);
    const states = new Map(snapshot.inboxStates.map((state) => [state.messageId, state]));
    return ok({
      items: messages.flatMap((message) => {
        const state = states.get(message.messageId);
        if (state?.deletedAtMs != null) return [];
        return [{
          ...inbox.payload(message),
          isRead: state?.readAtMs != null,
          isArchived: state?.archivedAtMs != null,
          readAtMs: state?.readAtMs ?? null,
          archivedAtMs: state?.archivedAtMs ?? null
        }];
      }),
      revision: snapshot.revision
    });
  });

  async function updateState(
    request: { requestIdentity: unknown; params: unknown; body: unknown },
    reply: FastifyReply,
    field: 'readAtMs' | 'archivedAtMs' | 'deletedAtMs'
  ) {
    const userId = accountId(request, reply);
    if (!userId) return reply;
    const { messageId } = request.params as { messageId: string };
    const body = request.body as { mutationId: string; baseRevision: number };
    const visible = (await inbox.pull(userId, 10000)).some((item) => item.messageId === messageId);
    if (!visible) {
      return reply.code(404).send({ code: 404, message: 'message not found', payload: {} });
    }
    const snapshot = await app.qt.userSync.bootstrap(userId);
    const previous = snapshot.inboxStates.find((item) => item.messageId === messageId);
    const payload = {
      readAtMs: previous?.readAtMs ?? null,
      archivedAtMs: previous?.archivedAtMs ?? null,
      deletedAtMs: previous?.deletedAtMs ?? null,
      [field]: Date.now()
    };
    const [result] = await app.qt.userSync.mutate(userId, [{
      mutationId: body.mutationId,
      entity: 'inboxState',
      operation: 'set',
      entityId: messageId,
      baseRevision: body.baseRevision,
      payload
    }]);
    return ok(result);
  }

  app.post('/v1/inbox/:messageId/read', { schema: { body: stateBody } },
    (request, reply) => updateState(request, reply, 'readAtMs'));
  app.post('/v1/inbox/:messageId/archive', { schema: { body: stateBody } },
    (request, reply) => updateState(request, reply, 'archivedAtMs'));
  app.delete('/v1/inbox/:messageId', { schema: { body: stateBody } },
    (request, reply) => updateState(request, reply, 'deletedAtMs'));

  app.get('/inbox/pull', {
    schema: {
      querystring: Type.Object({
        client_id: Type.String(),
        user_id: Type.Optional(Type.String()),
        username: Type.Optional(Type.String()),
        limit: Type.Optional(Type.Number({ default: 20 }))
      })
    }
  }, async (request) => {
    const query = request.query as { user_id?: string; username?: string; limit?: number };
    const userId = (query.user_id || query.username || 'guest').trim();
    const rows = await inbox.pull(userId, query.limit ?? 20);
    return ok({ items: rows.map((row) => inbox.payload(row)) });
  });
};
