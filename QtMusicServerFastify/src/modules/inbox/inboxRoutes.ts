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

function decodeBefore(value: string): [string, string] | null {
  try {
    if (!/^[A-Za-z0-9_-]+$/.test(value)) return null;
    const decoded: unknown = JSON.parse(Buffer.from(value, 'base64url').toString('utf8'));
    if (!Array.isArray(decoded) || decoded.length !== 2
      || typeof decoded[0] !== 'string' || !Number.isFinite(Date.parse(decoded[0]))
      || typeof decoded[1] !== 'string' || !decoded[1]) return null;
    return [decoded[0], decoded[1]];
  } catch {
    return null;
  }
}

export const inboxRoutes: FastifyPluginAsync = async (app) => {
  const inbox = new InboxService(app.qt.store);

  app.get('/v1/inbox', {
    schema: { querystring: Type.Object({
      limit: Type.Optional(Type.Integer({ minimum: 1, maximum: 200, default: 20 })),
      before: Type.Optional(Type.String({ minLength: 1, maxLength: 2048 }))
    }) }
  }, async (request, reply) => {
    const userId = accountId(request, reply);
    if (!userId) return reply;
    const query = request.query as { limit?: number; before?: string };
    const before = query.before ? decodeBefore(query.before) : null;
    if (query.before && !before) {
      return reply.code(400).send({ code: 400, message: 'invalid inbox cursor', payload: {} });
    }
    const [messages, snapshot] = await Promise.all([
      inbox.pull(userId),
      app.qt.userSync.bootstrap(userId)
    ]);
    const states = new Map(snapshot.inboxStates.map((state) => [state.messageId, state]));
    const visible = messages.filter((message) => states.get(message.messageId)?.deletedAtMs == null
      && (!before || message.createdAt < before[0]
        || (message.createdAt === before[0] && message.messageId < before[1])));
    const page = visible.slice(0, query.limit ?? 20);
    const hasMore = visible.length > page.length;
    const last = page.at(-1);
    return ok({
      items: page.map((message) => {
        const state = states.get(message.messageId);
        return {
          ...inbox.payload(message),
          isRead: state?.readAtMs != null,
          isArchived: state?.archivedAtMs != null,
          readAtMs: state?.readAtMs ?? null,
          archivedAtMs: state?.archivedAtMs ?? null
        };
      }),
      revision: snapshot.revision,
      hasMore,
      nextBefore: hasMore && last
        ? Buffer.from(JSON.stringify([last.createdAt, last.messageId])).toString('base64url')
        : ''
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
    const visible = (await inbox.pull(userId)).some((item) => item.messageId === messageId);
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

};
