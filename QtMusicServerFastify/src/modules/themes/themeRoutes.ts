import type { FastifyPluginAsync } from 'fastify';
import { Type } from '@sinclair/typebox';
import { ok } from '../../core/envelope.js';
import { MediaService } from '../media/mediaService.js';
import { ThemeService } from './themeService.js';

export const themeRoutes: FastifyPluginAsync = async (app) => {
  const themes = new ThemeService(app.qt.store, app.qt.catalog);
  const media = new MediaService(app.qt.catalog, app.qt.config);

  app.get('/themes', async () => {
    const rows = await themes.list();
    return ok({
      themes: rows.map((row) => ({
        theme_key: row.themeKey,
        title: row.title,
        keyword: row.keyword,
        cover_url: row.coverUrl,
        description: row.description,
        sort_order: row.sortOrder
      }))
    });
  });

  app.get('/themes/:themeKey/music', {
    schema: {
      querystring: Type.Object({
        limit: Type.Optional(Type.Number({ default: 30 })),
        offset: Type.Optional(Type.Number({ default: 0 }))
      })
    }
  }, async (request) => {
    const params = request.params as { themeKey: string };
    const query = request.query as { limit?: number; offset?: number };
    const rows = await themes.music(params.themeKey, query.limit ?? 30, query.offset ?? 0);
    return ok({ list: rows.map((row) => media.payload(row)) });
  });
};
