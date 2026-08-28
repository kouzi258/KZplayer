import type { AppConfig } from './core/config.js';
import type { MediaCatalog } from './catalog/mediaCatalog.js';
import type { Store } from './storage/store.js';

export interface ServerContext {
  config: AppConfig;
  catalog: MediaCatalog;
  store: Store;
}

declare module 'fastify' {
  interface FastifyInstance {
    qt: ServerContext;
  }
}
