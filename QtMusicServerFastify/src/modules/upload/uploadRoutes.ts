import type { FastifyPluginAsync } from 'fastify';
import { ok } from '../../core/envelope.js';
import { AuthService } from '../auth/authService.js';
import { UploadService } from './uploadService.js';

export const uploadRoutes: FastifyPluginAsync = async (app) => {
  const auth = new AuthService(app.qt.store);
  const upload = new UploadService(app.qt.store, app.qt.config);

  app.post('/upload', async (request, reply) => {
    const file = await request.file();
    if (!file) return reply.code(400).send({ code: 400, message: 'file required', payload: {} });

    let username = 'guest';
    let userId = String(request.headers['x-user-id'] ?? '').trim();
    const authHeader = String(request.headers.authorization ?? '');
    if (authHeader.toLowerCase().startsWith('bearer ')) {
      const user = await auth.userForToken(authHeader.slice(7).trim());
      if (user) {
        username = user.username;
        userId = user.userId;
      }
    }

    const fields = file.fields as Record<string, { value?: unknown }>;
    username = String(fields.username?.value ?? username).trim() || username;
    userId = String(fields.user_id?.value ?? userId).trim();

    const accepted = await upload.accept(file, username, userId);
    return ok({ upload_id: accepted.uploadId, size: accepted.size, status: 'pending_review' }, 'upload accepted');
  });
};
