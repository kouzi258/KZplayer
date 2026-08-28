import type { FastifyPluginAsync, FastifyRequest } from 'fastify';
import { Type } from '@sinclair/typebox';
import { ok } from '../../core/envelope.js';
import { AuthService } from '../auth/authService.js';
import { FavoriteService } from './favoriteService.js';

function bearerToken(request: FastifyRequest): string {
  const header = String(request.headers.authorization ?? '');
  return header.toLowerCase().startsWith('bearer ')
    ? header.slice(7).trim()
    : '';
}

export const favoriteRoutes: FastifyPluginAsync = async (app) => {
  const auth = new AuthService(app.qt.store);
  const favorites = new FavoriteService(app.qt.store);

  app.get('/favorites', {
    schema: {
      querystring: Type.Object({
        scope: Type.Optional(Type.String({ default: 'favorite' })),
        limit: Type.Optional(Type.Number({ default: 5000 })),
        offset: Type.Optional(Type.Number({ default: 0 }))
      })
    }
  }, async (request, reply) => {
    const user = await auth.userForToken(bearerToken(request));
    if (!user) {
      return reply.code(401).send({ code: 401, message: 'authentication required', payload: {} });
    }
    const query = request.query as { scope?: string; limit?: number; offset?: number };
    const rows = await favorites.list(
      user.userId,
      query.scope || 'favorite',
      query.limit ?? 5000,
      query.offset ?? 0
    );
    return ok({
      list: rows.map((row) => ({
        music_id: row.musicId,
        title: row.title,
        artist: row.artist,
        album: row.album,
        duration_ms: row.duration,
        stream_url: row.streamUrl || row.musicUrl,
        music_url: row.musicUrl || row.streamUrl,
        download_url: row.downloadUrl,
        cover_url: row.coverUrl,
        lyric_url: row.lyricUrl,
        quality: row.quality
      }))
    });
  });

  app.post('/favorites/mutate', async (request, reply) => {
    const user = await auth.userForToken(bearerToken(request));
    if (!user) {
      return reply.code(401).send({ code: 401, message: 'authentication required', payload: {} });
    }
    const body = (request.body ?? {}) as Record<string, unknown>;
    const musicId = String(body.music_id ?? '').trim();
    const scope = String(body.scope ?? 'favorite').trim() || 'favorite';
    if (!musicId) {
      return reply.code(400).send({ code: 400, message: 'music_id required', payload: {} });
    }

    if (Boolean(body.liked)) {
      await favorites.add({ ...body, user_id: user.userId, scope });
    } else {
      await favorites.remove(user.userId, scope, musicId);
    }
    return ok({ music_id: musicId, liked: Boolean(body.liked), scope });
  });
};
