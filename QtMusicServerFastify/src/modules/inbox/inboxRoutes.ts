import type { FastifyPluginAsync } from 'fastify';
import { Type } from '@sinclair/typebox';
import { ok } from '../../core/envelope.js';
import { InboxService } from './inboxService.js';

export const inboxRoutes: FastifyPluginAsync = async (app) => {
  const inbox = new InboxService(app.qt.store);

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
