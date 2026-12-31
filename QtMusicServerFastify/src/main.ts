import { buildApp } from './app.js';
import { buildAdminApp } from './admin/adminApp.js';
import { MdnsPublisher } from './discovery/mdnsPublisher.js';

const runtime = await buildApp();
const { app, config, identity } = runtime;
const { app: adminApp } = buildAdminApp(runtime);
const mdns = new MdnsPublisher({
  identity,
  port: config.port,
  protocolVersion: config.protocolVersion,
  enabled: config.mdnsEnabled,
  onWarning: (message, error) => app.log.warn({ error: error?.message }, message)
});

let shuttingDown = false;
async function shutdown(): Promise<void> {
  if (shuttingDown) return;
  shuttingDown = true;
  await mdns.stop();
  await Promise.allSettled([adminApp.close(), app.close()]);
}

try {
  await app.listen({ host: config.host, port: config.port });
  await adminApp.listen({ host: '127.0.0.1', port: config.adminPort });
  mdns.start();
  app.log.info(
    {
      serverId: identity.serverId,
      displayName: identity.displayName,
      port: config.port,
      adminPort: config.adminPort,
      certificateFingerprint: identity.fingerprintSha256
    },
    'QtMusic HTTPS server started'
  );
} catch (error) {
  await shutdown();
  throw error;
}

process.once('SIGINT', () => void shutdown());
process.once('SIGTERM', () => void shutdown());
