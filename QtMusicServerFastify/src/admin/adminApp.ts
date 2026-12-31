import { registeredDevice, verifier, isLocalRequest } from './adminAccess.js';
import type { DefaultMediaCatalog } from '../catalog/mediaCatalog.js';
import {
  UploadModerationError,
  type UploadModerationService
} from '../modules/upload/uploadModerationService.js';
import { randomBytes, randomUUID } from 'node:crypto';
import Fastify from 'fastify';
import { ok } from '../core/envelope.js';
import type { DeviceRepository } from '../security/deviceRepository.js';
import type { PairingService } from '../security/pairingService.js';
import type { ServerIdentity } from '../security/securityTypes.js';
import { adminPage } from './adminPage.js';
import type { MediaRepresentation } from '../modules/representations/mediaRepresentation.js';
import type { SessionService } from '../modules/session/sessionService.js';
import type { BootstrapService } from '../modules/bootstrap/bootstrapService.js';

export interface AdminContext {
  identity: ServerIdentity;
  catalog?: DefaultMediaCatalog;
  uploadModeration?: UploadModerationService;
  devices: DeviceRepository;
  pairing: PairingService;
  representations?: MediaRepresentation;
  sessions?: Pick<SessionService, 'revokeDevice'>;
  bootstrap?: Pick<BootstrapService, 'takePreparedCode'>;
}

function page(query: unknown) {
  const input = query as { offset?: string; limit?: string };
  return {
    offset: Math.min(2147483647, Math.max(0, Math.trunc(Number(input.offset) || 0))),
    limit: Math.max(1, Math.min(80, Math.trunc(Number(input.limit) || 20)))
  };
}
export function buildAdminApp(context: AdminContext, key = registeredDevice()) {
  const nonces = new WeakMap<object, string>();
  const app = Fastify({ logger: false, bodyLimit: 65536 });
  const accepted = verifier(key);
  const csrfToken = randomBytes(24).toString('base64url');

  app.addHook('onRequest', async (request, reply) => {
    const nonce = randomBytes(18).toString('base64');
    nonces.set(request, nonce);
    reply.header(
      'Content-Security-Policy',
      "default-src 'none'; script-src 'nonce-" +
        nonce +
        "'; style-src 'unsafe-inline'; img-src 'self' data:; connect-src 'self'; media-src 'self'; frame-ancestors 'none'; base-uri 'none'; form-action 'none'"
    );
    reply.headers({
      'cache-control': 'no-store',
      'x-frame-options': 'DENY',
      'referrer-policy': 'no-referrer',
      'x-content-type-options': 'nosniff'
    });
    if (!isLocalRequest(request))
      return reply.code(403).send({ code: 403, message: 'loopback access required', payload: {} });
  });
  app.addHook('preValidation', async (request, reply) => {
    if (!accepted(request)) {
      return reply.code(403).send({ code: 403, message: 'registered device required', payload: {} });
    }
    if (request.method !== 'GET' && request.headers['x-qtmusic-csrf'] !== csrfToken) {
      return reply.code(403).send({ code: 403, message: 'invalid management request', payload: {} });
    }
  });

  app.get('/', async (_request, reply) =>
    reply.type('text/html; charset=utf-8').send(
      adminPage({
        displayName: context.identity.displayName,
        serverId: context.identity.serverId,
        fingerprint: context.identity.fingerprintSha256,
        nonce: nonces.get(_request)!,
        csrfToken
      })
    )
  );

  app.post('/api/pairing-code', async () => ok(context.pairing.issueCode()));

  app.post('/api/bootstrap-code', async (_request, reply) => {
    const code = context.bootstrap?.takePreparedCode() ?? null;
    return code
      ? ok({ code })
      : reply.code(404).send({ code: 404, message: 'no pending bootstrap code', payload: {} });
  });

  app.get('/api/devices', async () =>
    ok({
      devices: (await context.devices.list()).map(
        ({ deviceId, displayName, createdAtMs, lastSeenAtMs, revokedAtMs }) => ({
          deviceId,
          displayName,
          createdAtMs,
          lastSeenAtMs,
          revokedAtMs
        })
      )
    })
  );

  const { catalog, uploadModeration: reviews } = context;
  const scan = () => {
    const s = catalog!.status();
    return { ...s, lastScanError: s.lastScanError ? '扫描失败，已保留上次成功的曲库，请检查目录和权限' : '' };
  };
  if (catalog) {
    app.get('/api/overview', async () => {
      const [devices, pending] = await Promise.all([context.devices.list(), reviews?.pendingCount() ?? 0]);
      return ok({
        library: catalog.stats(),
        scan: scan(),
        pending,
        devices: devices.filter((d) => d.revokedAtMs === null).length,
        cache: context.representations?.summary() ?? { bytes: 0, count: 0, pinned: 0 },
        recent: catalog
          .recent(6)
          .map(({ title, artist, album, quality, fileSize, updatedAt }) => ({
            title,
            artist,
            album,
            quality,
            fileSize,
            updatedAt
          }))
      });
    });
    app.get('/api/library', async (request) => {
      const { limit, offset } = page(request.query);
      const q = String((request.query as { q?: string }).q ?? '')
        .trim()
        .slice(0, 160);
      const { tracks, total, revision } = await catalog.search(q, limit, offset);
      return ok({
        total,
        revision,
        tracks: tracks.map(({ title, artist, album, quality, fileSize, updatedAt }) => ({
          title,
          artist,
          album,
          quality,
          fileSize,
          updatedAt
        }))
      });
    });
    app.get('/api/scan', async () => ok(scan()));
    app.post('/api/scan', async (req, reply) => {
      if (catalog.status().running)
        return reply.code(409).send({ code: 409, message: '扫描正在进行中', payload: {} });
      void catalog.reconcile((req.body as { full?: boolean })?.full === true).catch(() => {
        /* recorded in status */
      });
      return reply.code(202).send(ok(scan()));
    });
  }
  if (reviews) {
    app.get('/api/uploads', async (request) => {
      const { limit, offset } = page(request.query);
      const [rows, total] = await Promise.all([reviews.list(limit, offset), reviews.pendingCount()]);
      return ok({
        total,
        items: rows.map(({ uploadId, username, originalName, size, status, createdAt }) => ({
          uploadId,
          username,
          originalName,
          size,
          status,
          createdAt
        }))
      });
    });
    app.get('/api/uploads/:id/preview', async (req, reply) => {
      const { id } = req.params as { id: string };
      const { grant } = await reviews.createPreviewGrant(id);
      const audio = await reviews.openPreview(id, grant);
      return reply.type(audio.contentType).header('Content-Length', audio.size).send(audio.stream);
    });
    app.post('/api/uploads/:id/review', async (req, reply) => {
      const { id } = req.params as { id: string };
      const { action, reason } = (req.body ?? {}) as { action?: string; reason?: string };
      if (
        !action ||
        !['approve', 'reject', 'retry'].includes(action) ||
        (action === 'reject' &&
          (!reason || typeof reason !== 'string' || !reason.trim() || reason.length > 500))
      )
        return reply.code(400).send({ code: 400, message: '请检查审核操作和原因', payload: {} });
      const operation = randomUUID();
      const result =
        action === 'approve'
          ? await reviews.approve(id, operation, 'local-admin')
          : action === 'reject'
            ? await reviews.reject(id, operation, 'local-admin', reason!.trim())
            : await reviews.retry(
                id,
                operation,
                'local-admin',
                typeof reason === 'string' ? reason.slice(0, 500) : ''
              );
      return ok({ status: result.status });
    });
  }
  app.setErrorHandler((error, _req, reply) => {
    const code = error instanceof UploadModerationError ? error.httpStatus : 500;
    reply
      .code(code)
      .send({
        code,
        message: code === 404 ? '记录已变化，请刷新' : '操作未完成，请检查服务状态',
        payload: {}
      });
  });

  app.post('/api/devices/:deviceId/revoke', async (request, reply) => {
    const { deviceId } = request.params as { deviceId: string };
    const revoked = await context.devices.revoke(deviceId, Date.now());
    if (!revoked) {
      return reply.code(404).send({ code: 404, message: 'device not found', payload: {} });
    }
    await context.sessions?.revokeDevice(deviceId);
    return ok({ deviceId, revoked: true });
  });

  app.get('/api/representations', async (request) =>
    ok({
      total: context.representations?.summary().count ?? 0,
      enabled: context.representations?.toolsReady() ?? false,
      artifacts: (
        context.representations?.listArtifacts(page(request.query).limit, page(request.query).offset) ?? []
      ).map((item) => ({
        artifactKey: item.artifactKey,
        mediaId: item.mediaId,
        profile: item.profile,
        fileSize: item.fileSize,
        lastAccessedAt: item.lastAccessedAt,
        pinned: item.pinned
      }))
    })
  );

  app.post('/api/representations/:artifactKey/pin', async (request, reply) => {
    if (!context.representations) {
      return reply.code(503).send({ code: 503, message: 'representations unavailable', payload: {} });
    }
    const { artifactKey } = request.params as { artifactKey: string };
    const body = (request.body ?? {}) as { pinned?: boolean };
    if (typeof body.pinned !== 'boolean')
      return reply.code(400).send({ code: 400, message: '请选择是否固定', payload: {} });
    if (!context.representations.setPinned(artifactKey, body.pinned)) {
      return reply.code(404).send({ code: 404, message: 'artifact not found', payload: {} });
    }
    return ok({ artifactKey, pinned: body.pinned !== false });
  });

  return { app, csrfToken };
}
