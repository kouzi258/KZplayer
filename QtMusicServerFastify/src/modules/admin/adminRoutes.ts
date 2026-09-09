import type { FastifyPluginAsync } from 'fastify';
import { ok } from '../../core/envelope.js';

function isAdministrator(request: { requestIdentity: unknown }): boolean {
  const identity = request.requestIdentity as { kind?: string; roles?: string[] } | null;
  return Boolean(identity?.kind === 'account'
    && identity.roles?.some((role) => role === 'owner' || role === 'admin'));
}

export const adminRoutes: FastifyPluginAsync = async (app) => {
  app.get('/v1/admin/status', async (request, reply) => {
    const identity = request.requestIdentity;
    if (!isAdministrator(request)) {
      return reply.code(403).send({ code: 403, message: 'administrator role required', payload: {} });
    }
    return ok({
      initialized: (await app.qt.bootstrap?.status())?.initialized ?? true,
      roles: identity?.kind === 'account' ? identity.roles : [],
      capabilities: ['status', 'users', 'devices', 'device-revoke']
    });
  });

  app.get('/v1/admin/users', async (request, reply) => {
    if (!isAdministrator(request)) {
      return reply.code(403).send({ code: 403, message: 'administrator role required', payload: {} });
    }
    const users = (await app.qt.accounts.list()).map((account) => ({
      userId: account.userId,
      username: account.username,
      displayName: account.displayName,
      roles: [account.role],
      disabled: account.disabledAt !== null
    }));
    return ok({ users });
  });

  app.get('/v1/admin/devices', async (request, reply) => {
    if (!isAdministrator(request)) {
      return reply.code(403).send({ code: 403, message: 'administrator role required', payload: {} });
    }
    const devices = (await app.qt.devices.list()).map((device) => ({
      deviceId: device.deviceId,
      displayName: device.displayName,
      lastSeen: new Date(device.lastSeenAtMs).toISOString(),
      revoked: device.revokedAtMs !== null
    }));
    return ok({ devices });
  });

  app.post('/v1/admin/devices/revoke', async (request, reply) => {
    if (!isAdministrator(request)) {
      return reply.code(403).send({ code: 403, message: 'administrator role required', payload: {} });
    }
    const deviceId = String(
      (request.body as { deviceId?: unknown } | null)?.deviceId ?? ''
    ).trim();
    if (!deviceId) {
      return reply.code(400).send({ code: 400, message: 'deviceId is required', payload: {} });
    }
    const revoked = await app.qt.devices.revoke(deviceId, Date.now());
    return revoked
      ? ok({ deviceId, revoked: true })
      : reply.code(404).send({ code: 404, message: 'active device not found', payload: {} });
  });
};
