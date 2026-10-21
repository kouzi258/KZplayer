import type { FastifyPluginAsync } from 'fastify';
import { ok } from '../../core/envelope.js';
import { UploadIntakeError } from './uploadIntakeService.js';

export const uploadRoutes: FastifyPluginAsync = async (app) => {
  app.post('/upload', async (request, reply) => {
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
};
