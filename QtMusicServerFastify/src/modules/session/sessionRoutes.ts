import { Type } from '@sinclair/typebox';
import type { FastifyPluginAsync, FastifyReply } from 'fastify';
import { ok } from '../../core/envelope.js';
import { bearerToken } from '../../security/requestAuthPlugin.js';
import { SessionCredentialError } from './sessionService.js';
import { AccountCreationError, accountRegistrationPolicy, createOrdinaryAccount,
  type OrdinaryAccountInput } from '../accounts/accountCreationService.js';

const loginBody = Type.Object({
  username: Type.String({ minLength: 1, maxLength: 128 }),
  password: Type.String({ minLength: 1, maxLength: 1024 })
});

function unauthorized(reply: FastifyReply) {
  return reply.code(401).send({
    code: 401,
    message: 'invalid account credential',
    payload: {}
  });
}

export const sessionRoutes: FastifyPluginAsync = async (app) => {
  app.post('/v1/session/register', { schema: { body: Type.Object({
    username: Type.String({ minLength: accountRegistrationPolicy.usernameMinLength,
      maxLength: accountRegistrationPolicy.usernameMaxLength }),
    password: Type.String({ minLength: accountRegistrationPolicy.passwordMinLength,
      maxLength: accountRegistrationPolicy.passwordMaxLength }),
    displayName: Type.Optional(Type.String({ maxLength: accountRegistrationPolicy.displayNameMaxLength }))
  }, { additionalProperties: false }) } }, async (request, reply) => {
    if (request.requestIdentity?.kind !== 'device')
      return reply.code(403).send({ code: 403, message: 'paired device required', payload: {} });
    const body = request.body as OrdinaryAccountInput;
    try {
      const account = await createOrdinaryAccount(app.qt.accounts, body);
      const session = await app.qt.sessions.login(
        request.requestIdentity.deviceId, account.username, body.password);
      return reply.code(201).send(ok(session));
    } catch (error) {
      if (error instanceof AccountCreationError)
        return reply.code(error.status).send({ code: error.status, message: error.message, payload: {} });
      throw error;
    }
  });

  app.post('/v1/session/login', { schema: { body: loginBody } }, async (request, reply) => {
    if (request.requestIdentity?.kind !== 'device') return unauthorized(reply);
    const body = request.body as { username: string; password: string };
    try {
      return ok(await app.qt.sessions.login(
        request.requestIdentity.deviceId,
        body.username,
        body.password
      ));
    } catch (error) {
      if (error instanceof SessionCredentialError) return unauthorized(reply);
      throw error;
    }
  });

  app.post('/v1/session/refresh', {
    config: { sessionRefreshRoute: true }
  }, async (request, reply) => {
    const token = bearerToken(request.headers.authorization);
    if (!token) return unauthorized(reply);
    try {
      return ok(await app.qt.sessions.refresh(token));
    } catch (error) {
      if (error instanceof SessionCredentialError) return unauthorized(reply);
      throw error;
    }
  });

  app.post('/v1/session/logout', async (request, reply) => {
    if (request.requestIdentity?.kind !== 'account') return unauthorized(reply);
    const token = bearerToken(request.headers.authorization);
    if (!token) return unauthorized(reply);
    await app.qt.sessions.logout(token);
    return ok({ loggedOut: true });
  });

  app.get('/v1/session/me', async (request, reply) => {
    if (request.requestIdentity?.kind !== 'account') return unauthorized(reply);
    return ok(request.requestIdentity);
  });
};
