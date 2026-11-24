import type { FastifyPluginAsync, FastifyReply } from 'fastify';
import { Type } from '@sinclair/typebox';
import { ok } from '../../core/envelope.js';
import { AccountCreationError, createOrdinaryAccount } from '../accounts/accountCreationService.js';
import { UploadModerationError } from '../upload/uploadModerationService.js';
import { TagDomainError } from '../tags/tagTypes.js';
import type { ProposalDecision } from '../tags/tagProposalService.js';

export function isAdministrator(request: { requestIdentity: unknown }): boolean {
  const identity = request.requestIdentity as { kind?: string; roles?: string[] } | null;
  return Boolean(identity?.kind === 'account'
    && identity.roles?.some((role) => role === 'owner' || role === 'admin'));
}

export const adminRoutes: FastifyPluginAsync = async (app) => {
  function denied(reply: FastifyReply) {
    return reply.code(403).send({ code: 403, message: 'administrator role required', payload: {} });
  }

  async function moderationReply<T extends object>(reply: FastifyReply, action: () => Promise<T>) {
    try {
      return ok(await action());
    } catch (error) {
      if (error instanceof UploadModerationError) {
        return reply.code(error.httpStatus).send({
          code: error.httpStatus, message: error.message, payload: { error_code: error.code }
        });
      }
      if (error instanceof TagDomainError) {
        return reply.code(error.httpStatus).send({
          code: error.httpStatus, message: error.message, payload: { error_code: error.code }
        });
      }
      throw error;
    }
  }

  app.get('/v1/admin/status', async (request, reply) => {
    const identity = request.requestIdentity;
    if (!isAdministrator(request)) {
      return reply.code(403).send({ code: 403, message: 'administrator role required', payload: {} });
    }
    return ok({
      initialized: (await app.qt.bootstrap?.status())?.initialized ?? true,
      roles: identity?.kind === 'account' ? identity.roles : [],
      capabilities: [
        'status', 'users', 'user-create', 'devices', 'device-revoke',
        'upload-review', 'upload-preview', 'inbox-send', 'tag-admin', 'mv-admin'
      ]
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

  app.post('/v1/admin/users', {
    schema: { body: Type.Object({
      username: Type.String({ minLength: 3, maxLength: 128 }),
      password: Type.String({ minLength: 10, maxLength: 1024 }),
      displayName: Type.Optional(Type.String({ minLength: 1, maxLength: 128 }))
    }) }
  }, async (request, reply) => {
    if (!isAdministrator(request)) return denied(reply);
    const body = request.body as {
      username: string;
      password: string;
      displayName?: string;
    };
    const username = body.username.trim();
    let account;
    try {
      account = await createOrdinaryAccount(app.qt.accounts, { ...body, username });
    } catch (error) {
      if (error instanceof AccountCreationError)
        return reply.code(error.status).send({ code: error.status, message: error.message, payload: {} });
      throw error;
    }
    return reply.code(201).send(ok({
      user: {
        userId: account.userId,
        username: account.username,
        displayName: account.displayName,
        roles: [account.role],
        disabled: false
      }
    }));
  });

  app.post('/v1/admin/inbox', {
    schema: { body: Type.Object({
      userId: Type.String({ minLength: 1, maxLength: 128 }),
      subject: Type.String({ minLength: 1, maxLength: 255 }),
      body: Type.String({ minLength: 1, maxLength: 8192 }),
      category: Type.Optional(Type.String({ minLength: 1, maxLength: 64 }))
    }) }
  }, async (request, reply) => {
    if (!isAdministrator(request)) return denied(reply);
    const body = request.body as {
      userId: string;
      subject: string;
      body: string;
      category?: string;
    };
    if (!await app.qt.accounts.findById(body.userId)) {
      return reply.code(404).send({ code: 404, message: 'account not found', payload: {} });
    }
    await app.qt.inbox.createPrivate(
      body.userId,
      body.subject,
      body.body,
      body.category ?? 'notice'
    );
    return ok({ sent: true });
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

  app.get('/v1/admin/uploads', async (request, reply) => {
    if (!isAdministrator(request)) return denied(reply);
    const query = request.query as { limit?: unknown; offset?: unknown };
    const limit = Number(query.limit ?? 100);
    const offset = Number(query.offset ?? 0);
    const uploads = await app.qt.uploadModeration.list(
      Number.isSafeInteger(limit) ? limit : 100,
      Number.isSafeInteger(offset) ? offset : 0
    );
    return ok({ uploads });
  });

  app.get('/v1/admin/tag-proposals', {
    schema: { querystring: Type.Object({
      limit: Type.Optional(Type.Number({ default: 100, minimum: 1, maximum: 200 })),
      offset: Type.Optional(Type.Number({ default: 0, minimum: 0 }))
    }) }
  }, async (request, reply) => {
    if (!isAdministrator(request)) return denied(reply);
    const query = request.query as { limit?: number; offset?: number };
    return ok({
      proposals: await app.qt.tagProposals.pending(query.limit ?? 100, query.offset ?? 0)
    });
  });

  app.post('/v1/admin/tag-proposals/:proposalId/review', {
    schema: { body: Type.Union([
      Type.Object({
        kind: Type.Literal('accept'),
        prominence: Type.Optional(Type.Union([
          Type.Literal('primary'), Type.Literal('secondary')
        ]))
      }),
      Type.Object({
        kind: Type.Literal('merge'),
        targetTagKey: Type.String({ minLength: 1, maxLength: 96 }),
        prominence: Type.Optional(Type.Union([
          Type.Literal('primary'), Type.Literal('secondary')
        ]))
      }),
      Type.Object({
        kind: Type.Literal('reject'),
        reason: Type.String({ minLength: 1, maxLength: 2048 })
      })
    ]) }
  }, async (request, reply) => {
    if (!isAdministrator(request)) return denied(reply);
    const identity = request.requestIdentity;
    const { proposalId } = request.params as { proposalId: string };
    return moderationReply(reply, async () => ({
      proposal: await app.qt.tagProposals.review({
        proposalId,
        reviewerId: identity?.kind === 'account' ? identity.userId : '',
        decision: request.body as ProposalDecision
      })
    }));
  });

  app.post('/v1/admin/uploads/:uploadId/preview-grant', async (request, reply) => {
    if (!isAdministrator(request)) return denied(reply);
    const { uploadId } = request.params as { uploadId: string };
    return moderationReply(reply, () => app.qt.uploadModeration.createPreviewGrant(uploadId));
  });

  app.get('/v1/admin/uploads/:uploadId/preview', {
    config: { publicConnectionRoute: true }
  }, async (request, reply) => {
    const { uploadId } = request.params as { uploadId: string };
    const { grant } = request.query as { grant?: unknown };
    try {
      const preview = await app.qt.uploadModeration.openPreview(uploadId, String(grant ?? ''));
      reply.header('Content-Type', preview.contentType);
      reply.header('Content-Length', String(preview.size));
      return reply.send(preview.stream);
    } catch (error) {
      if (error instanceof UploadModerationError) {
        return reply.code(error.httpStatus).send({
          code: error.httpStatus, message: error.message, payload: { error_code: error.code }
        });
      }
      throw error;
    }
  });

  app.post('/v1/admin/uploads/:uploadId/approve', async (request, reply) => {
    if (!isAdministrator(request)) return denied(reply);
    const identity = request.requestIdentity;
    const { uploadId } = request.params as { uploadId: string };
    const { operationId } = request.body as { operationId?: unknown };
    return moderationReply(reply, () => app.qt.uploadModeration.approve(
      uploadId, String(operationId ?? ''),
      identity?.kind === 'account' ? identity.userId : ''
    ));
  });

  app.post('/v1/admin/uploads/:uploadId/reject', async (request, reply) => {
    if (!isAdministrator(request)) return denied(reply);
    const identity = request.requestIdentity;
    const { uploadId } = request.params as { uploadId: string };
    const body = request.body as { operationId?: unknown; reason?: unknown };
    return moderationReply(reply, () => app.qt.uploadModeration.reject(
      uploadId, String(body.operationId ?? ''),
      identity?.kind === 'account' ? identity.userId : '', String(body.reason ?? '')
    ));
  });

  app.post('/v1/admin/uploads/:uploadId/retry', async (request, reply) => {
    if (!isAdministrator(request)) return denied(reply);
    const identity = request.requestIdentity;
    const { uploadId } = request.params as { uploadId: string };
    const body = request.body as { operationId?: unknown; reason?: unknown };
    return moderationReply(reply, () => app.qt.uploadModeration.retry(
      uploadId, String(body.operationId ?? ''),
      identity?.kind === 'account' ? identity.userId : '', String(body.reason ?? '')
    ));
  });
};
