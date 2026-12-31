import { isLocalRequest } from './admin/adminAccess.js';
import cors from '@fastify/cors';
import multipart from '@fastify/multipart';
import Fastify from 'fastify';
import { join } from 'node:path';
import { mkdir } from 'node:fs/promises';
import { DefaultMediaCatalog } from './catalog/mediaCatalog.js';
import { MediaCatalogScanner } from './catalog/mediaCatalogScanner.js';
import { SqliteMediaCatalogRepository } from './catalog/sqlite/sqliteMediaCatalogRepository.js';
import { loadConfig } from './core/config.js';
import { healthRoutes } from './modules/health/healthRoutes.js';
import { contextPlugin } from './plugins/contextPlugin.js';
import { JsonFileStore } from './storage/jsonStore.js';
import { MySqlStore } from './storage/mysql/mysqlStore.js';
import { mediaRoutes } from './modules/media/mediaRoutes.js';
import { uploadRoutes } from './modules/upload/uploadRoutes.js';
import { inboxRoutes } from './modules/inbox/inboxRoutes.js';
import { themeRoutes } from './modules/themes/themeRoutes.js';
import { tagRoutes } from './modules/tags/tagRoutes.js';
import { playlistRoutes } from './modules/playlists/playlistRoutes.js';
import { catalogRoutes } from './modules/catalog/catalogRoutes.js';
import { loadOrCreateServerIdentity } from './security/serverIdentity.js';
import { SqliteDeviceRepository } from './security/sqlite/sqliteDeviceRepository.js';
import { PairingService } from './security/pairingService.js';
import { requestAuthPlugin } from './security/requestAuthPlugin.js';
import { connectionRoutes } from './modules/connection/connectionRoutes.js';
import { CatalogMediaFileLocator } from './modules/media/catalogMediaFileLocator.js';
import { SqliteRepresentationRepository } from './modules/representations/sqliteRepresentationRepository.js';
import { ExternalFfmpegAdapter } from './modules/representations/externalFfmpegAdapter.js';
import { MediaRepresentation } from './modules/representations/mediaRepresentation.js';
import { representationRoutes } from './modules/representations/representationRoutes.js';
import { mvRoutes } from './modules/mv/mvRoutes.js';
import type { TranscodeAdapter } from './modules/representations/transcodeAdapter.js';
import { LegacyAccountRepository } from './modules/accounts/legacyAccountRepository.js';
import { MySqlAccountRepository } from './modules/accounts/mysqlAccountRepository.js';
import { LegacySessionRepository } from './modules/session/legacySessionRepository.js';
import { MySqlSessionRepository } from './modules/session/mysqlSessionRepository.js';
import { SessionService } from './modules/session/sessionService.js';
import { sessionRoutes } from './modules/session/sessionRoutes.js';
import { LegacyUserSyncRepository } from './modules/sync/legacyUserSyncRepository.js';
import { MySqlUserSyncRepository } from './modules/sync/mysqlUserSyncRepository.js';
import { UserSyncService } from './modules/sync/userSyncService.js';
import { syncRoutes } from './modules/sync/syncRoutes.js';
import { MySqlBootstrapRepository } from './modules/bootstrap/mysqlBootstrapRepository.js';
import { BootstrapService } from './modules/bootstrap/bootstrapService.js';
import { bootstrapRoutes } from './modules/bootstrap/bootstrapRoutes.js';
import { adminRoutes } from './modules/admin/adminRoutes.js';
import { LegacyUploadRepository } from './modules/upload/legacyUploadRepository.js';
import { MySqlUploadRepository } from './modules/upload/mysqlUploadRepository.js';
import { UploadIntakeService } from './modules/upload/uploadIntakeService.js';
import { UploadModerationService } from './modules/upload/uploadModerationService.js';
import { InboxService } from './modules/inbox/inboxService.js';
import { id } from './core/ids.js';
import { LegacyTagRepository } from './modules/tags/legacyTagRepository.js';
import { MySqlTagRepository } from './modules/tags/mysqlTagRepository.js';
import { TagCatalogService } from './modules/tags/tagCatalogService.js';
import { TrackTagService } from './modules/tags/trackTagService.js';
import { LegacyTagProposalRepository } from './modules/tags/legacyTagProposalRepository.js';
import { MySqlTagProposalRepository } from './modules/tags/mysqlTagProposalRepository.js';
import { TagProposalService } from './modules/tags/tagProposalService.js';

export async function buildApp(overrides: { transcodeAdapter?: TranscodeAdapter } = {}) {
  const config = loadConfig();
  await mkdir(config.dataDir, { recursive: true });
  await mkdir(config.musicDir, { recursive: true });
  await mkdir(config.uploadDir, { recursive: true });
  await mkdir(config.coverDir, { recursive: true });
  await mkdir(config.lyricDir, { recursive: true });

  const identity = await loadOrCreateServerIdentity(config.serverIdentity);
  const devices = new SqliteDeviceRepository(config.securityDatabasePath);
  const pairing = new PairingService(devices, {
    protocolVersion: config.protocolVersion
  });
  const app = Fastify({
    logger: true,
    https: {
      cert: identity.certificatePem,
      key: identity.privateKeyPem
    }
  });
  const store = config.storageDriver === 'mysql'
    ? new MySqlStore(config.mysql)
    : new JsonFileStore(join(config.dataDir, 'qtmusic-store.json'));
  if (store instanceof MySqlStore) {
    await store.initialize();
    app.addHook('onClose', async () => store.close());
  }
  const accounts = store instanceof MySqlStore
    ? new MySqlAccountRepository(store.connectionPool())
    : new LegacyAccountRepository(store);
  const sessionRepository = store instanceof MySqlStore
    ? new MySqlSessionRepository(store.connectionPool())
    : new LegacySessionRepository(store);
  const sessions = new SessionService(accounts, sessionRepository);
  const userSyncRepository = store instanceof MySqlStore
    ? new MySqlUserSyncRepository(store.connectionPool())
    : new LegacyUserSyncRepository(store);
  const userSync = new UserSyncService(userSyncRepository);
  const uploadRepository = store instanceof MySqlStore
    ? new MySqlUploadRepository(store.connectionPool())
    : new LegacyUploadRepository(store);
  const inbox = new InboxService(store);
  const uploadIntake = new UploadIntakeService(
    uploadRepository,
    inbox,
    { uploadDir: config.uploadDir, ...config.uploads },
    { now: () => new Date(), nextId: () => id('upl_') }
  );
  const bootstrap = store instanceof MySqlStore
    ? new BootstrapService(
        new MySqlBootstrapRepository(store.connectionPool()),
        config.bootstrap
      )
    : undefined;
  if (bootstrap) {
    const bootstrapCode = await bootstrap.prepare();
    if (bootstrapCode) {
      app.log.warn('owner bootstrap is pending; retrieve its one-time code through the loopback admin command');
    }
  }
  const catalog = new DefaultMediaCatalog(
    new SqliteMediaCatalogRepository(config.catalogDatabasePath),
    new MediaCatalogScanner(config.musicDir),
    config.catalogRescanSeconds * 1000
  );
  const initialCatalog = await catalog.initialize();
  if (!initialCatalog) {
    app.log.warn({ status: catalog.status() }, 'initial media catalog scan failed; serving last snapshot');
  }
  const refreshTimer = setInterval(() => void catalog.refreshIfStale(), config.catalogRescanSeconds*1000);
  refreshTimer.unref();
  app.addHook('onClose', async () => clearInterval(refreshTimer));
  const tagRepository = store instanceof MySqlStore
    ? new MySqlTagRepository(store.connectionPool())
    : new LegacyTagRepository(store);
  await tagRepository.initialize();
  const tagCatalog = new TagCatalogService(tagRepository);
  const trackTags = new TrackTagService(tagRepository, catalog);
  const tagProposalRepository = store instanceof MySqlStore
    ? new MySqlTagProposalRepository(store.connectionPool())
    : new LegacyTagProposalRepository(store);
  const tagProposals = new TagProposalService(
    tagProposalRepository, tagCatalog, uploadRepository, catalog, undefined, trackTags);
  const uploadModeration = new UploadModerationService(
    uploadRepository,
    catalog,
    inbox,
    { uploadDir: config.uploadDir, musicDir: config.musicDir },
    { now: () => new Date(), nextGrant: () => id('prv_') },
    tagProposals
  );
  const representations = new MediaRepresentation(
    new CatalogMediaFileLocator(catalog, config),
    new SqliteRepresentationRepository(config.representations.databasePath),
    overrides.transcodeAdapter ?? new ExternalFfmpegAdapter(
      config.representations.ffmpegPath,
      config.representations.ffprobePath
    ),
    config
  );
  await representations.initialize();

  await app.register(contextPlugin({
    config,
    catalog,
    store,
    identity,
    devices,
    pairing,
    representations,
    accounts,
    sessions,
    userSync,
    uploadIntake,
    uploadModeration,
    inbox,
    tagCatalog,
    trackTags,
    tagProposals,
    bootstrap
  }));
  app.addHook('onClose', async () => {
    await representations.close();
    await catalog.close();
    await devices.close();
  });
  app.addHook('onRequest',async (req,reply)=>{
    const route=req.routeOptions.url ?? '';
    const adminOnly = route.startsWith('/v1/admin/') || route==='/v1/bootstrap/owner'
      || (req.method==='POST' && route==='/tags') || route==='/media/:musicId/tags/:tagKey';
    if (adminOnly && !isLocalRequest(req))
      return reply.code(403).send({code:403,message:'local administration required',payload:{}});
  });
  await app.register(cors, { origin: true });
  // Let the intake meter observe the first byte beyond the policy limit so it
  // can persist a precise upload_failed result instead of accepting truncation.
  await app.register(multipart, {
    limits: { fileSize: config.uploads.maxFileBytes + 1 }
  });
  await app.register(requestAuthPlugin(sessions, devices));
  if (bootstrap) await app.register(bootstrapRoutes(bootstrap));
  await app.register(adminRoutes);
  await app.register(healthRoutes({
    storageReady: () => store.health(),
    catalogReadable: () => Boolean(catalog.status().lastScanAt)
  }));
  await app.register(connectionRoutes);
  await app.register(sessionRoutes);
  await app.register(syncRoutes);
  await app.register(catalogRoutes);
  await app.register(mediaRoutes);
  await app.register(representationRoutes);
  await app.register(mvRoutes);
  await app.register(uploadRoutes);
  await app.register(inboxRoutes);
  await app.register(themeRoutes);
  await app.register(tagRoutes);
  await app.register(playlistRoutes);

  return {
    app, config, identity, devices, pairing, representations, accounts, sessions, catalog,
    userSync, uploadIntake, uploadModeration, inbox, tagCatalog, trackTags,
    tagProposals, bootstrap
  };
}
