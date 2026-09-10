import { randomBytes } from 'node:crypto';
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
  devices: DeviceRepository;
  pairing: PairingService;
  representations?: MediaRepresentation;
  sessions?: Pick<SessionService, 'revokeDevice'>;
  bootstrap?: Pick<BootstrapService, 'takePreparedCode'>;
}

function isLoopback(address: string | undefined): boolean {
  return !address
    || address === '127.0.0.1'
    || address === '::1'
    || address === '::ffff:127.0.0.1';
}

export function buildAdminApp(context: AdminContext) {
  const app = Fastify({ logger: true });
  const csrfToken = randomBytes(24).toString('base64url');

  app.addHook('onRequest', async (request, reply) => {
    if (!isLoopback(request.socket.localAddress)) {
      return reply.code(403).send({ code: 403, message: 'loopback access required', payload: {} });
    }
    if (
      request.method !== 'GET'
      && request.headers['x-qtmusic-csrf'] !== csrfToken
    ) {
      return reply.code(403).send({ code: 403, message: 'invalid management request', payload: {} });
    }
  });

  app.get('/', async (_request, reply) => reply
    .type('text/html; charset=utf-8')
    .send(adminPage({
      displayName: context.identity.displayName,
      serverId: context.identity.serverId,
      fingerprint: context.identity.fingerprintSha256,
      csrfToken
    })));

  app.post('/api/pairing-code', async () => ok(context.pairing.issueCode()));

  app.post('/api/bootstrap-code', async (_request, reply) => {
    const code = context.bootstrap?.takePreparedCode() ?? null;
    return code
      ? ok({ code })
      : reply.code(404).send({ code: 404, message: 'no pending bootstrap code', payload: {} });
  });

  app.get('/api/devices', async () => ok({ devices: await context.devices.list() }));

  app.post('/api/devices/:deviceId/revoke', async (request, reply) => {
    const { deviceId } = request.params as { deviceId: string };
    const revoked = await context.devices.revoke(deviceId, Date.now());
    if (!revoked) {
      return reply.code(404).send({ code: 404, message: 'device not found', payload: {} });
    }
    await context.sessions?.revokeDevice(deviceId);
    return ok({ deviceId, revoked: true });
  });

  app.get('/api/representations', async () => ok({
    enabled: context.representations?.toolsReady() ?? false,
    artifacts: (context.representations?.listArtifacts() ?? []).map((item) => ({
      artifactKey: item.artifactKey,
      mediaId: item.mediaId,
      profile: item.profile,
      fileSize: item.fileSize,
      lastAccessedAt: item.lastAccessedAt,
      pinned: item.pinned
    }))
  }));

  app.post('/api/representations/:artifactKey/pin', async (request, reply) => {
    if (!context.representations) {
      return reply.code(503).send({ code: 503, message: 'representations unavailable', payload: {} });
    }
    const { artifactKey } = request.params as { artifactKey: string };
    const body = (request.body ?? {}) as { pinned?: boolean };
    if (!context.representations.setPinned(artifactKey, body.pinned !== false)) {
      return reply.code(404).send({ code: 404, message: 'artifact not found', payload: {} });
    }
    return ok({ artifactKey, pinned: body.pinned !== false });
  });

  return { app, csrfToken };
}
