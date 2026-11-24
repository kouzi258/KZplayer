import type { FastifyPluginAsync, FastifyReply } from 'fastify';
import { ok } from '../../core/envelope.js';
import { parseByteRange } from '../media/byteRangeParser.js';
import { parseRepresentationProfile } from './representationProfiles.js';
import { selectAdaptiveProfile } from './adaptiveStreamingPolicy.js';
import type { RepresentationArtifact, RepresentationResult } from './representationTypes.js';

function payload(result: RepresentationResult) {
  const contentUrl = result.artifact
    ? `/media/representations/${encodeURIComponent(result.artifact.mediaId)}/${result.artifact.profile}/content`
    : '';
  return {
    state: result.state,
    requested_profile: result.requestedProfile,
    actual_profile: result.actualProfile,
    retry_after_seconds: result.retryAfterSeconds ?? 0,
    message: result.message ?? '',
    representation: result.artifact ? {
      media_id: result.artifact.mediaId,
      profile: result.artifact.profile,
      content_url: contentUrl,
      version_tag: result.artifact.versionTag,
      content_type: result.artifact.contentType,
      file_size: result.artifact.fileSize
    } : null,
    fallback: {
      media_id: result.fallback.mediaId,
      actual_profile: result.fallback.actualProfile,
      stream_url: result.fallback.streamUrl,
      download_url: result.fallback.downloadUrl,
      version_tag: result.fallback.versionTag,
      content_type: result.fallback.contentType,
      file_size: result.fallback.fileSize
    }
  };
}

function resultStatus(result: RepresentationResult): number {
  if (result.state === 'preparing') return 202;
  if (result.state === 'unavailable') return 503;
  if (result.state === 'failed') return 422;
  return 200;
}

function applyHeaders(reply: FastifyReply, artifact: RepresentationArtifact): void {
  reply.header('Accept-Ranges', 'bytes');
  reply.header('Content-Type', artifact.contentType);
  reply.header('ETag', `"${artifact.versionTag}"`);
  reply.header('Cache-Control', 'private, max-age=31536000, immutable');
  reply.header('Content-Disposition', `inline; filename="${artifact.artifactKey}.m4a"`);
}

export const representationRoutes: FastifyPluginAsync = async (app) => {
  async function resolveRequest(
    method: 'resolve' | 'request',
    params: { mediaId: string; profile: string },
    reply: FastifyReply,
    body?: unknown
  ) {
    if (params.profile === 'auto' && method === 'request') {
      const network = body && typeof body === 'object' ? (body as { network?: unknown }).network : undefined;
      const profile = selectAdaptiveProfile(network);
      const previous = network && typeof network === 'object'
        ? (network as { current_profile?: unknown }).current_profile : undefined;
      const upgrading = (previous === 'speech-saver' && profile !== 'speech-saver')
        || (previous === 'data-saver' && profile === 'balanced');
      let result = await app.qt.representations.request(params.mediaId, profile);
      if (!result) return reply.code(404).send({ code: 404, message: 'music not found', payload: {} });
      // A prepared emergency rendition can start immediately while a higher one is queued.
      if (!upgrading && profile !== 'speech-saver' && result.state === 'preparing') {
        const emergency = await app.qt.representations.resolve(params.mediaId, 'speech-saver');
        if (emergency?.state === 'ready') result = emergency;
      }
      if (result.state === 'ready' && profile !== 'speech-saver') {
        // Reuse the bounded, deduplicated queue; never transcode on the HTTP thread.
        await app.qt.representations.request(params.mediaId, 'speech-saver');
      }
      const response = payload(result);
      if (result.state === 'preparing') reply.header('Retry-After', String(result.retryAfterSeconds ?? 2));
      return reply.code(resultStatus(result)).send(ok({
        ...response, requested_profile: 'auto', selected_profile: result.artifact?.profile ?? profile,
        actual_profile: result.artifact?.profile ?? null,
        // Automatic playback must wait for AAC rather than silently switching to the original.
        fallback: null
      }));
    }
    const profile = parseRepresentationProfile(params.profile);
    if (!profile) return reply.code(400).send({ code: 400, message: 'unsupported profile', payload: {} });
    const result = method === 'request'
      ? await app.qt.representations.request(params.mediaId, profile)
      : await app.qt.representations.resolve(params.mediaId, profile);
    if (!result) return reply.code(404).send({ code: 404, message: 'music not found', payload: {} });
    return reply.code(resultStatus(result)).send(ok(payload(result)));
  }

  app.get('/media/representations/:mediaId/:profile', (request, reply) =>
    resolveRequest('resolve', request.params as { mediaId: string; profile: string }, reply));
  app.post('/media/representations/:mediaId/:profile/prepare', (request, reply) =>
    resolveRequest('request', request.params as { mediaId: string; profile: string }, reply, request.body));

  async function sendContent(request: { params: unknown; headers: { range?: string } }, reply: FastifyReply, head: boolean) {
    const params = request.params as { mediaId: string; profile: string };
    const profile = parseRepresentationProfile(params.profile);
    if (!profile) return reply.code(400).send({ code: 400, message: 'unsupported profile', payload: {} });
    const resolved = await app.qt.representations.resolve(params.mediaId, profile);
    if (!resolved) return reply.code(404).send({ code: 404, message: 'music not found', payload: {} });
    if (!resolved.artifact) return reply.code(409).send({ code: 409, message: 'representation not ready', payload: {} });
    const parsed = parseByteRange(request.headers.range, resolved.artifact.fileSize);
    if (parsed.kind === 'invalid' || parsed.kind === 'unsatisfiable') {
      reply.header('Accept-Ranges', 'bytes');
      reply.header('Content-Range', `bytes */${resolved.artifact.fileSize}`);
      return reply.code(416).send();
    }
    const range = parsed.kind === 'single' ? parsed.range : undefined;
    applyHeaders(reply, resolved.artifact);
    if (range) {
      reply.header('Content-Range', `bytes ${range.start}-${range.end}/${resolved.artifact.fileSize}`);
      reply.header('Content-Length', String(range.length));
      reply.code(206);
    } else {
      reply.header('Content-Length', String(resolved.artifact.fileSize));
      reply.code(200);
    }
    if (head) return reply.send();
    const opened = await app.qt.representations.open(params.mediaId, profile, range);
    if (!opened) return reply.code(409).send({ code: 409, message: 'representation changed', payload: {} });
    return reply.send(opened.stream);
  }

  app.head('/media/representations/:mediaId/:profile/content', (request, reply) =>
    sendContent(request, reply, true));
  app.get('/media/representations/:mediaId/:profile/content', (request, reply) =>
    sendContent(request, reply, false));
};
