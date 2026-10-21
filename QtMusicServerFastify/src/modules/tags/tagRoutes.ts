import type { FastifyPluginAsync, FastifyReply } from 'fastify';
import { Type } from '@sinclair/typebox';
import { ok } from '../../core/envelope.js';
import { isAdministrator } from '../admin/adminRoutes.js';
import { MediaService } from '../media/mediaService.js';
import { TagService } from './tagService.js';
import { TagDomainError, type TagProminence } from './tagTypes.js';

function actorId(request: { requestIdentity: unknown }): string {
  const identity = request.requestIdentity as { kind?: string; userId?: string } | null;
  return identity?.kind === 'account' ? identity.userId ?? '' : '';
}

function denied(reply: FastifyReply) {
  return reply.code(403).send({
    code: 403, message: 'administrator role required', payload: {}
  });
}

async function tagReply<T extends object>(reply: FastifyReply, action: () => Promise<T>) {
  try {
    return ok(await action());
  } catch (error) {
    if (error instanceof TagDomainError) {
      return reply.code(error.httpStatus).send({
        code: error.httpStatus,
        message: error.message,
        payload: { error_code: error.code }
      });
    }
    return reply.code(400).send({
      code: 400,
      message: error instanceof Error ? error.message : String(error),
      payload: {}
    });
  }
}

export const tagRoutes: FastifyPluginAsync = async (app) => {
  const tags = new TagService(app.qt.tagCatalog, app.qt.trackTags);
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
    if (!isAdministrator(request)) return denied(reply);
    const body = request.body as {
      tag_key?: string;
      title: string;
      description?: string;
      color?: string;
    };
    return tagReply(reply, async () => {
      const tag = await tags.upsert({
        tagKey: body.tag_key,
        title: body.title,
        description: body.description,
        color: body.color,
        actorId: actorId(request)
      });
      return { tag: tags.payload(tag) };
    });
  });

  app.get('/tags/:tagKey/music', {
    schema: {
      querystring: Type.Object({
        limit: Type.Optional(Type.Number({ default: 30, minimum: 0 })),
        offset: Type.Optional(Type.Number({ default: 0, minimum: 0 }))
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
    return ok({
      list: rows.map(({ tag, assignment }) => tags.assignedPayload(tag, assignment))
    });
  });

  app.post('/media/:musicId/tags/:tagKey', {
    schema: {
      body: Type.Optional(Type.Object({
        prominence: Type.Optional(Type.Union([
          Type.Literal('primary'),
          Type.Literal('secondary')
        ], { default: 'secondary' })),
        weight: Type.Optional(Type.Number({ default: 0 }))
      }))
    }
  }, async (request, reply) => {
    if (!isAdministrator(request)) return denied(reply);
    const params = request.params as { musicId: string; tagKey: string };
    const body = (request.body ?? {}) as { prominence?: TagProminence; weight?: number };
    return tagReply(reply, async () => ({
      link: await tags.link({
        musicId: params.musicId,
        tagKey: params.tagKey,
        prominence: body.prominence ?? 'secondary',
        weight: body.weight,
        actorId: actorId(request)
      })
    }));
  });

  app.delete('/media/:musicId/tags/:tagKey', async (request, reply) => {
    if (!isAdministrator(request)) return denied(reply);
    const params = request.params as { musicId: string; tagKey: string };
    return tagReply(reply, async () => {
      await tags.unlink(params.musicId, params.tagKey);
      return {};
    });
  });

  app.post('/v1/uploads/:uploadId/tag-proposals', {
    schema: {
      body: Type.Object({
        operationId: Type.String({ minLength: 1, maxLength: 128 }),
        enteredTitle: Type.String({ minLength: 1, maxLength: 128 }),
        requestedProminence: Type.Optional(Type.Union([
          Type.Literal('primary'),
          Type.Literal('secondary')
        ], { default: 'secondary' }))
      })
    }
  }, async (request, reply) => {
    const identity = request.requestIdentity;
    if (!identity || identity.kind !== 'account') {
      return reply.code(403).send({
        code: 403, message: 'account session required', payload: {}
      });
    }
    const { uploadId } = request.params as { uploadId: string };
    const body = request.body as {
      operationId: string;
      enteredTitle: string;
      requestedProminence?: TagProminence;
    };
    return tagReply(reply, async () => ({
      proposal: await app.qt.tagProposals.submit({
        actorId: identity.userId,
        operationId: body.operationId,
        uploadId,
        enteredTitle: body.enteredTitle,
        requestedProminence: body.requestedProminence ?? 'secondary'
      })
    }));
  });

  app.get('/v1/uploads/:uploadId/tag-proposals', async (request, reply) => {
    const identity = request.requestIdentity;
    if (!identity || identity.kind !== 'account') {
      return reply.code(403).send({
        code: 403, message: 'account session required', payload: {}
      });
    }
    const { uploadId } = request.params as { uploadId: string };
    return tagReply(reply, async () => ({
      proposals: await app.qt.tagProposals.forUpload(uploadId, identity.userId)
    }));
  });
};
