import type { FastifyPluginAsync } from 'fastify';
import { Type } from '@sinclair/typebox';
import { ok } from '../../core/envelope.js';
import { MediaService } from '../media/mediaService.js';
import { PlaylistService } from './playlistService.js';

export const playlistRoutes: FastifyPluginAsync = async (app) => {
  const playlists = new PlaylistService(app.qt.store, app.qt.config, app.qt.catalog);
  const media = new MediaService(app.qt.catalog, app.qt.config);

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

  app.get('/playlists', {
    schema: {
      querystring: Type.Object({
        user_id: Type.Optional(Type.String()),
        include_public: Type.Optional(Type.Boolean({ default: true }))
      })
    }
  }, async (request) => {
    const query = request.query as { user_id?: string; include_public?: boolean };
    const rows = await playlists.list(query.user_id ?? '', query.include_public ?? true);
    const links = await app.qt.store.playlistSongs();
    return ok({
      list: rows.map((row) => playlists.playlistPayload(
        row,
        links.filter((link) => link.playlistId === row.playlistId).length
      ))
    });
  });

  app.post('/playlists', {
    schema: {
      body: Type.Object({
        user_id: Type.Optional(Type.String()),
        title: Type.String(),
        cover_url: Type.Optional(Type.String()),
        description: Type.Optional(Type.String()),
        is_public: Type.Optional(Type.Boolean())
      })
    }
  }, async (request, reply) => {
    try {
      const body = request.body as {
        user_id?: string;
        title: string;
        cover_url?: string;
        description?: string;
        is_public?: boolean;
      };
      const playlist = await playlists.create({
        userId: body.user_id ?? '',
        title: body.title,
        coverUrl: body.cover_url,
        description: body.description,
        isPublic: body.is_public
      });
      return ok({ playlist: playlists.playlistPayload(playlist) });
    } catch (error) {
      return reply.code(400).send({ code: 400, message: (error as Error).message, payload: {} });
    }
  });

  app.patch('/playlists/:playlistId', {
    schema: {
      body: Type.Object({
        user_id: Type.Optional(Type.String()),
        title: Type.Optional(Type.String()),
        cover_url: Type.Optional(Type.String()),
        description: Type.Optional(Type.String()),
        is_public: Type.Optional(Type.Boolean()),
        sort_order: Type.Optional(Type.Number())
      })
    }
  }, async (request, reply) => {
    try {
      const params = request.params as { playlistId: string };
      const body = request.body as {
        user_id?: string;
        title?: string;
        cover_url?: string;
        description?: string;
        is_public?: boolean;
        sort_order?: number;
      };
      const playlist = await playlists.update({
        playlistId: params.playlistId,
        userId: body.user_id,
        title: body.title,
        coverUrl: body.cover_url,
        description: body.description,
        isPublic: body.is_public,
        sortOrder: body.sort_order
      });
      return ok({ playlist: playlists.playlistPayload(playlist) });
    } catch (error) {
      return reply.code(400).send({ code: 400, message: (error as Error).message, payload: {} });
    }
  });

  app.delete('/playlists/:playlistId', async (request) => {
    const params = request.params as { playlistId: string };
    await playlists.remove(params.playlistId);
    return ok({});
  });

  app.get('/playlists/:playlistId/music', async (request, reply) => {
    try {
      const params = request.params as { playlistId: string };
      const rows = await playlists.songs(params.playlistId);
      return ok({ list: rows.map((row) => media.payload(row)) });
    } catch (error) {
      return reply.code(404).send({ code: 404, message: (error as Error).message, payload: {} });
    }
  });

  app.post('/playlists/:playlistId/music/:musicId', {
    schema: {
      body: Type.Optional(Type.Object({
        position: Type.Optional(Type.Number())
      }))
    }
  }, async (request, reply) => {
    try {
      const params = request.params as { playlistId: string; musicId: string };
      const body = (request.body ?? {}) as { position?: number };
      await playlists.addSong(params.playlistId, params.musicId, body.position);
      return ok({});
    } catch (error) {
      return reply.code(400).send({ code: 400, message: (error as Error).message, payload: {} });
    }
  });

  app.delete('/playlists/:playlistId/music/:musicId', async (request) => {
    const params = request.params as { playlistId: string; musicId: string };
    await playlists.removeSong(params.playlistId, params.musicId);
    return ok({});
  });
};
