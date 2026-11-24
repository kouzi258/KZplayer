import type { FastifyPluginAsync } from 'fastify';
import { ok } from '../../core/envelope.js';

interface HealthDependencies {
  storageReady(): Promise<boolean>;
  catalogReadable(): boolean;
  timeoutMs?: number;
}

/** A timed-out backend operation stays single-flight until it actually settles. */
export function healthRoutes(dependencies: HealthDependencies): FastifyPluginAsync {
  return async (app) => {
    const timeoutMs = dependencies.timeoutMs ?? 2500;
    if (!Number.isFinite(timeoutMs) || timeoutMs <= 0) {
      throw new Error('Health probe timeout must be a positive number');
    }
    let pendingStorage: Promise<boolean> | undefined;
    let cancelTimeout: (() => void) | undefined;

    function storageReady(): Promise<boolean> {
      if (pendingStorage) return pendingStorage;
      let finish!: (ready: boolean) => void;
      const result = new Promise<boolean>((resolve) => { finish = resolve; });
      pendingStorage = result;
      const timer = setTimeout(() => finish(false), timeoutMs);
      cancelTimeout = () => { clearTimeout(timer); finish(false); };

      // Catch both synchronous throws and rejected promises. Public health
      // responses deliberately contain no backend messages or credentials.
      void Promise.resolve().then(() => dependencies.storageReady())
        .catch(() => false)
        .then((ready) => {
          clearTimeout(timer);
          finish(ready === true);
          if (pendingStorage === result) {
            pendingStorage = undefined;
            cancelTimeout = undefined;
          }
        });
      return result;
    }

    async function snapshot() {
      const storage = await storageReady();
      let catalog = false;
      try { catalog = dependencies.catalogReadable(); } catch { /* unavailable */ }
      const ready = storage && catalog;
      return {
        status: ready ? 'ready' : 'degraded', alive: true, ready, degraded: !ready,
        dependencies: {
          storage: storage ? 'ready' : 'unavailable',
          catalog: catalog ? 'ready' : 'unavailable'
        }
      };
    }

    app.addHook('onClose', async () => { cancelTimeout?.(); });
    app.addHook('onSend', async (_request, reply) => {
      reply.header('cache-control', 'no-store');
    });
    const options = { config: { publicConnectionRoute: true } };
    app.get('/health/live', options, async () => ok({ status: 'alive' }));
    // Preserve the existing JSON readiness contract for older clients/probes.
    app.get('/health', options, async () => ok(await snapshot()));
    app.get('/health/ready', options, async (_request, reply) => {
      const result = await snapshot();
      return reply.code(result.ready ? 200 : 503).send(ok(result));
    });
  };
}
