import { buildApp } from './app.js';

const { app, config, identity } = await buildApp();

await app.listen({ host: config.host, port: config.port });
app.log.info({
  serverId: identity.serverId,
  displayName: identity.displayName,
  port: config.port,
  certificateFingerprint: identity.fingerprintSha256
}, 'QtMusic HTTPS server started');
