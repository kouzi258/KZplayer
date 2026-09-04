import type { FastifyPluginAsync } from 'fastify';
import { Type } from '@sinclair/typebox';
import { ok } from '../../core/envelope.js';
import { MediaService } from '../media/mediaService.js';
import { TagService } from './tagService.js';

export const tagRoutes: FastifyPluginAsync = async (app) => {
  const tags = new TagService(app.qt.store, app.qt.catalog);
  const media = new MediaService(app.qt.catalog, app.qt.config);

  app.get('/tags', async () => {
    const rows = await tags.list();
    return ok({ list: rows.map((row) => tags.payload(row)) });
  });

  app.post('/tags', {
    schema: {
      body: Type.Object({
        tag_key: Type.Optional(Type.String()),
        title: Type.String(),
        description: Type.Optional(Type.String()),
        color: Type.Optional(Type.String())
      })
    }
  }, async (request, reply) => {
    try {
      const body = request.body as { tag_key?: string; title: string; description?: string; color?: string };
      const tag = await tags.upsert({
        tagKey: body.tag_key,
        title: body.title,
        description: body.description,
        color: body.color
      });
      return ok({ tag: tags.payload(tag) });
    } catch (error) {
      return reply.code(400).send({ code: 400, message: (error as Error).message, payload: {} });
    }
  });

  app.get('/tags/:tagKey/music', {
    schema: {
      querystring: Type.Object({
        limit: Type.Optional(Type.Number({ default: 30 })),
        offset: Type.Optional(Type.Number({ default: 0 }))
      })
    }
  }, async (request) => {
    const params = request.params as { tagKey: string };
    const query = request.query as { limit?: number; offset?: number };
    const rows = await tags.music(params.tagKey, query.limit ?? 30, query.offset ?? 0);
    return ok({ list: rows.map((row) => media.payload(row)) });
  });

  app.get('/media/:musicId/tags', async (request) => {
    const params = request.params as { musicId: string };
    const rows = await tags.tagsForMusic(params.musicId);
    return ok({ list: rows.map((row) => tags.payload(row)) });
  });

  app.post('/media/:musicId/tags/:tagKey', {
    schema: {
      body: Type.Optional(Type.Object({
        weight: Type.Optional(Type.Number({ default: 0 }))
      }))
    }
  }, async (request, reply) => {
    try {
      const params = request.params as { musicId: string; tagKey: string };
      const body = (request.body ?? {}) as { weight?: number };
      const link = await tags.link({ musicId: params.musicId, tagKey: params.tagKey, weight: body.weight });
      return ok({ link });
    } catch (error) {
      return reply.code(400).send({ code: 400, message: (error as Error).message, payload: {} });
    }
  });

  app.delete('/media/:musicId/tags/:tagKey', async (request) => {
    const params = request.params as { musicId: string; tagKey: string };
    await tags.unlink(params.musicId, params.tagKey);
    return ok({});
  });
};
