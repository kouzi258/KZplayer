import type { FastifyPluginAsync } from 'fastify';
import { ok } from '../../core/envelope.js';

export const playlistRoutes: FastifyPluginAsync = async (app) => {
  app.get('/v1/playlists', async (request, reply) => {
    if (request.requestIdentity?.kind !== 'account') {
      return reply.code(403).send({
        code: 403, message: 'account session required', payload: {}
      });
    }
    const snapshot = await app.qt.userSync.bootstrap(request.requestIdentity.userId);
    return ok({
      revision: snapshot.revision,
      playlists: snapshot.playlists.map((playlist) => ({
        ...playlist,
        items: snapshot.playlistItems.filter((item) =>
          item.playlistId === playlist.playlistId)
      }))
    });
  });
};
