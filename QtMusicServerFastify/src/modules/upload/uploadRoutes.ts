import type { FastifyPluginAsync } from 'fastify';
import { ok } from '../../core/envelope.js';
import { maxUploadPartBytes, UploadIntakeError } from './uploadIntakeService.js';

export const uploadRoutes: FastifyPluginAsync = async (app) => {
  await app.qt.uploadIntake.expireParts();
  const expiry = setInterval(() => void app.qt.uploadIntake.expireParts(), 60 * 60 * 1000);
  expiry.unref();
  app.addHook('onClose', async () => { clearInterval(expiry); });

  app.delete<{ Params: { id: string } }>('/v1/uploads/parts/:id', async (request, reply) => {
    const identity = request.requestIdentity;
    if (identity?.kind !== 'account') return reply.code(403).send({ message: 'account required' });
    if (!/^[a-zA-Z0-9-]{16,64}$/.test(request.params.id)) return reply.code(400).send();
    await app.qt.uploadIntake.discardPart(identity.userId, request.params.id);
    return ok({}, 'transfer discarded');
  });

  for (const path of ['/upload', '/v1/uploads/parts']) {
    app.post(path, async (request, reply) => {
      try {
        const identity = request.requestIdentity;
        if (!identity || identity.kind !== 'account') {
          throw new UploadIntakeError('account_required', 'account session required', 403);
        }
        const account = await app.qt.accounts.findById(identity.userId);
        if (!account || account.disabledAt) {
          throw new UploadIntakeError('account_required', 'active account required', 403);
        }
        const file = await request.file();
        if (!file) {
          return reply.code(400).send({ code: 400, message: 'file required', payload: {} });
        }
        if (path === '/v1/uploads/parts' || request.headers['x-qtmusic-transfer']) {
          const partSize = request.headers['x-qtmusic-part-size'];
          const received = await app.qt.uploadIntake.receivePart({
            actor: { userId: account.userId, username: account.username },
            fileName: file.filename || 'upload.bin',
            stream: file.file
          }, String(request.headers['x-qtmusic-transfer'] ?? ''),
          Number(request.headers['x-qtmusic-offset']), Number(request.headers['x-qtmusic-total']),
          partSize === undefined ? undefined : Number(partSize));
          reply.header('X-QtMusic-Max-Part', String(maxUploadPartBytes));
          return ok(received, 'part accepted');
        }
        const accepted = await app.qt.uploadIntake.accept({
          actor: { userId: account.userId, username: account.username },
          fileName: file.filename || 'upload.bin',
          stream: file.file
        });
        return ok({
          upload_id: accepted.uploadId,
          size: accepted.size,
          status: accepted.status
        }, 'upload accepted');
      } catch (error) {
        if (error instanceof UploadIntakeError) {
          return reply.code(error.httpStatus).send({
            code: error.httpStatus,
            message: error.message,
            payload: { error_code: error.code }
          });
        }
        throw error;
      }
    });
  }
};
