import fp from 'fastify-plugin';
import type { FastifyPluginAsync } from 'fastify';
import type { ServerContext } from '../serverContext.js';

export function contextPlugin(context: ServerContext): FastifyPluginAsync {
  return fp(async (app) => {
    app.decorate('qt', context);
  }, { name: 'qtmusic-context' });
}
