import type { FastifyPluginAsync, FastifyReply, FastifyRequest } from 'fastify';
import { Type } from '@sinclair/typebox';
import { ok } from '../../core/envelope.js';
import { parseByteRange } from './byteRangeParser.js';
import { MediaService } from './mediaService.js';
import {
  MediaChangedError,
  MediaStreamService,
  type MediaFileDescriptor
} from './mediaStreamService.js';

const pagingQuery = Type.Object({
  limit: Type.Optional(Type.Number({ default: 20 })),
  offset: Type.Optional(Type.Number({ default: 0 }))
});

function encodedFileName(fileName: string): string {
  const safe = fileName.replace(/[\r\n]/g, '_');
  return encodeURIComponent(safe).replace(
    /['()*]/g,
    (character) => `%${character.charCodeAt(0).toString(16).toUpperCase()}`
  );
}

function applyMediaHeaders(
  reply: FastifyReply,
  descriptor: MediaFileDescriptor,
  disposition: 'inline' | 'attachment'
): void {
  reply.header('Accept-Ranges', 'bytes');
  reply.header('Content-Type', descriptor.contentType);
  reply.header('ETag', descriptor.etag);
  reply.header('Last-Modified', descriptor.lastModified.toUTCString());
  reply.header(
    'Content-Disposition',
    `${disposition}; filename*=UTF-8''${encodedFileName(descriptor.fileName)}`
  );
}

async function descriptorFor(
  request: FastifyRequest,
  reply: FastifyReply,
  streams: MediaStreamService
): Promise<MediaFileDescriptor | null> {
  const params = request.params as { musicId: string };
  try {
    const descriptor = await streams.describe(params.musicId);
    if (!descriptor) {
      reply.code(404).send({ code: 404, message: 'music not found', payload: {} });
    }
    return descriptor;
  } catch (error) {
    if (error instanceof MediaChangedError) {
      reply.code(409).send({ code: 409, message: 'media changed', payload: {} });
      return null;
    }
    throw error;
  }
}

async function sendHead(
  request: FastifyRequest,
  reply: FastifyReply,
  streams: MediaStreamService,
  disposition: 'inline' | 'attachment'
): Promise<FastifyReply> {
  const descriptor = await descriptorFor(request, reply, streams);
  if (!descriptor) return reply;
  applyMediaHeaders(reply, descriptor, disposition);
  reply.header('Content-Length', String(descriptor.fileSize));
  return reply.code(200).send();
}

async function sendMedia(
  request: FastifyRequest,
  reply: FastifyReply,
  streams: MediaStreamService,
  disposition: 'inline' | 'attachment'
): Promise<FastifyReply> {
  const descriptor = await descriptorFor(request, reply, streams);
  if (!descriptor) return reply;

  const parsedRange = parseByteRange(request.headers.range, descriptor.fileSize);
  if (parsedRange.kind === 'invalid' || parsedRange.kind === 'unsatisfiable') {
    reply.header('Accept-Ranges', 'bytes');
    reply.header('Content-Range', `bytes */${descriptor.fileSize}`);
    return reply.code(416).send();
  }
  const range = parsedRange.kind === 'single' ? parsedRange.range : undefined;
  try {
    const stream = await streams.open(descriptor, range);
    applyMediaHeaders(reply, descriptor, disposition);
    if (range) {
      reply.header('Content-Range', `bytes ${range.start}-${range.end}/${descriptor.fileSize}`);
      reply.header('Content-Length', String(range.length));
      reply.code(206);
    } else {
      reply.header('Content-Length', String(descriptor.fileSize));
      reply.code(200);
    }
    return reply.send(stream);
  } catch (error) {
    if (error instanceof MediaChangedError) {
      return reply.code(409).send({ code: 409, message: 'media changed', payload: {} });
    }
    throw error;
  }
}

export const mediaRoutes: FastifyPluginAsync = async (app) => {
  const media = new MediaService(app.qt.catalog, app.qt.config);
  const streams = new MediaStreamService(app.qt.catalog, app.qt.config);

  app.get('/media/list', { schema: { querystring: pagingQuery } }, async (request) => {
    const query = request.query as { limit?: number; offset?: number };
    const rows = await media.list(query.limit ?? 20, query.offset ?? 0);
    return ok({ list: rows.map((row) => media.payload(row)) });
  });

  app.get('/media/search', {
    schema: {
      querystring: Type.Object({
        keyword: Type.Optional(Type.String({ maxLength: 256 })),
        q: Type.Optional(Type.String({ maxLength: 256 })),
        limit: Type.Optional(Type.Number({ default: 30 })),
        offset: Type.Optional(Type.Number({ default: 0 }))
      })
    }
  }, async (request) => {
    const query = request.query as { keyword?: string; q?: string; limit?: number; offset?: number };
    const rows = await media.search(query.keyword || query.q || '', query.limit ?? 30, query.offset ?? 0);
    return ok({ list: rows.map((row) => media.payload(row)) });
  });

  app.head('/media/stream/:musicId', (request, reply) =>
    sendHead(request, reply, streams, 'inline'));
  app.get('/media/stream/:musicId', (request, reply) =>
    sendMedia(request, reply, streams, 'inline'));

  app.head('/media/download/:musicId', (request, reply) =>
    sendHead(request, reply, streams, 'attachment'));
  app.get('/media/download/:musicId', (request, reply) =>
    sendMedia(request, reply, streams, 'attachment'));

  app.head('/download/:musicId', (request, reply) =>
    sendHead(request, reply, streams, 'attachment'));
  app.get('/download/:musicId', (request, reply) =>
    sendMedia(request, reply, streams, 'attachment'));
};
