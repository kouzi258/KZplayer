import type { FastifyPluginAsync } from 'fastify';
import { Type } from '@sinclair/typebox';
import { ok } from '../../core/envelope.js';
import { MediaService } from '../media/mediaService.js';

const pageQuery = Type.Object({
  limit: Type.Optional(Type.Number({ default: 100, minimum: 1, maximum: 5000 })),
  offset: Type.Optional(Type.Number({ default: 0, minimum: 0 }))
});

export const catalogRoutes: FastifyPluginAsync = async (app) => {
  const media = new MediaService(app.qt.catalog, app.qt.config);

  app.get('/catalog/snapshot', {
    schema: { querystring: pageQuery }
  }, async (request) => {
    const query = request.query as { limit?: number; offset?: number };
    const snapshot = await app.qt.catalog.snapshot(query.limit ?? 100, query.offset ?? 0);
    return ok({
      revision: snapshot.revision,
      total: snapshot.total,
      list: snapshot.tracks.map((track) => media.payload(track))
    });
  });

  app.get('/catalog/changes', {
    schema: {
      querystring: Type.Object({
        since: Type.Number({ minimum: 0 }),
        limit: Type.Optional(Type.Number({ default: 500, minimum: 1, maximum: 5000 }))
      })
    }
  }, async (request) => {
    const query = request.query as { since: number; limit?: number };
    const page = await app.qt.catalog.changesSince(query.since, query.limit ?? 500);
    return ok({
      from_revision: page.fromRevision,
      to_revision: page.toRevision,
      current_revision: page.currentRevision,
      has_more: page.hasMore,
      changes: page.changes.map((change) => ({
        revision: change.revision,
        sequence: change.sequence,
        kind: change.kind,
        music_id: change.mediaId,
        version_tag: change.versionTag,
        changed_at: change.changedAt,
        music: media.payload(change.track)
      }))
    });
  });
};
