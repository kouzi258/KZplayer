import type { FastifyPluginAsync } from 'fastify';
import { Type } from '@sinclair/typebox';
import { ok } from '../../core/envelope.js';
import { isAdministrator } from '../admin/adminRoutes.js';
import { parseByteRange } from '../media/byteRangeParser.js';
import { MvCatalog, MvChangedError } from './mvCatalog.js';

export const mvRoutes: FastifyPluginAsync = async (app) => {
  const catalog = new MvCatalog(app.qt.catalog, app.qt.config);
  await catalog.initialize();
  app.addHook('onClose', () => catalog.close());
  app.get('/catalog/mvs', { schema: { querystring: Type.Object({
    limit: Type.Optional(Type.Integer({ minimum: 1, maximum: 500, default: 500 })),
    offset: Type.Optional(Type.Integer({ minimum: 0, default: 0 }))
  }) } }, async (request) => {
    await catalog.refresh();
    const { limit = 500, offset = 0 } = request.query as { limit?: number; offset?: number };
    const snapshot = catalog.snapshot();
    return ok({ revision: snapshot.revision, total: snapshot.records.length,
      list: snapshot.records.slice(offset, offset + limit).map((record) => catalog.payload(record)) });
  });
  app.get('/media/:musicId/mv', async (request, reply) => {
    const { musicId } = request.params as { musicId: string };
    if (!await app.qt.catalog.findById(musicId)) return reply.code(404).send({ code: 404, message: 'music not found', payload: {} });
    await catalog.refresh();
    const record = catalog.forMusic(musicId);
    return ok({ available: record !== null, mv: record ? catalog.payload(record) : null });
  });
  for (const method of ['HEAD', 'GET'] as const) app.route({ method, url: '/media/mv/:mvId', handler: async (request, reply) => {
    const { mvId } = request.params as { mvId: string };
    await catalog.refresh();
    const record = catalog.byId(mvId);
    if (!record) return reply.code(404).send({ code: 404, message: 'MV not found', payload: {} });
    let handle;
    try {
      handle = await catalog.openRecord(record);
      const { v } = request.query as { v?: string };
      if (v && v !== record.versionTag) throw new MvChangedError('MV changed');
      const parsed = parseByteRange(request.headers.range, record.fileSize);
      reply.header('Accept-Ranges', 'bytes');
      if (parsed.kind === 'invalid' || parsed.kind === 'unsatisfiable') {
        await handle.close();
        return reply.code(416).header('Content-Range', `bytes */${record.fileSize}`).send();
      }
      const range = parsed.kind === 'single' ? parsed.range : undefined;
      reply.header('Content-Type', record.contentType).header('ETag', `"${record.versionTag}"`)
        .header('Last-Modified', record.lastModified).header('Cache-Control', 'private, no-cache')
        .header('Content-Length', String(range?.length ?? record.fileSize));
      if (range) reply.code(206).header('Content-Range', `bytes ${range.start}-${range.end}/${record.fileSize}`);
      if (method === 'HEAD') { await handle.close(); return reply.send(); }
      return reply.send(handle.createReadStream(range ? { start: range.start, end: range.end } : {}));
    } catch (error) {
      await handle?.close().catch(() => {});
      const changed = error instanceof MvChangedError;
      return reply.code(changed ? 409 : 404).send({ code: changed ? 409 : 404,
        message: changed ? 'MV changed; refresh catalog' : 'MV not found', payload: {} });
    }
  } });
  app.get('/v1/admin/mvs', async (request, reply) => {
    if (!isAdministrator(request)) return reply.code(403).send({ code: 403, message: 'administrator role required', payload: {} });
    await catalog.refresh(true);
    const snapshot = catalog.adminSnapshot();
    return ok({ revision: snapshot.revision, bindings: snapshot.bindings,
      files: snapshot.files.map((file) => ({ relative_path: file.relativePath, file_size: file.fileSize, content_type: file.contentType })),
      list: snapshot.records.map((record) => ({ ...catalog.payload(record), relative_path: record.relativePath, binding: record.binding })) });
  });
  const update = async (request: { requestIdentity: unknown; params: unknown; body?: unknown }, reply: import('fastify').FastifyReply, remove: boolean) => {
    if (!isAdministrator(request)) return reply.code(403).send({ code: 403, message: 'administrator role required', payload: {} });
    const { musicId } = request.params as { musicId: string };
    if (!await app.qt.catalog.findById(musicId)) return reply.code(404).send({ code: 404, message: 'music not found', payload: {} });
    try {
      await catalog.setBinding(musicId, remove ? undefined : (request.body as { relative_path: string | null }).relative_path);
      const record = catalog.forMusic(musicId);
      return ok({ available: record !== null, mv: record ? catalog.payload(record) : null });
    } catch { return reply.code(400).send({ code: 400, message: 'invalid or unavailable MV relative path', payload: {} }); }
  };
  app.put('/v1/admin/mvs/:musicId', { schema: { body: Type.Object({
    relative_path: Type.Union([Type.String({ minLength: 1, maxLength: 1024 }), Type.Null()])
  }, { additionalProperties: false }) } }, (request, reply) => update(request, reply, false));
  app.delete('/v1/admin/mvs/:musicId', (request, reply) => update(request, reply, true));
};
