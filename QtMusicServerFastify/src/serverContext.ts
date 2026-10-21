import type { AppConfig } from './core/config.js';
import type { MediaCatalog } from './catalog/mediaCatalog.js';
import type { Store } from './storage/store.js';
import type { DeviceRepository } from './security/deviceRepository.js';
import type { PairingService } from './security/pairingService.js';
import type { ServerIdentity } from './security/securityTypes.js';
import type { MediaRepresentation } from './modules/representations/mediaRepresentation.js';
import type { AccountRepository } from './modules/accounts/accountRepository.js';
import type { SessionService } from './modules/session/sessionService.js';
import type { UserSyncService } from './modules/sync/userSyncService.js';
import type { BootstrapService } from './modules/bootstrap/bootstrapService.js';
import type { UploadIntakeService } from './modules/upload/uploadIntakeService.js';
import type { UploadModerationService } from './modules/upload/uploadModerationService.js';
import type { InboxService } from './modules/inbox/inboxService.js';
import type { TagCatalogService } from './modules/tags/tagCatalogService.js';
import type { TrackTagService } from './modules/tags/trackTagService.js';
import type { TagProposalService } from './modules/tags/tagProposalService.js';

export interface ServerContext {
  config: AppConfig;
  catalog: MediaCatalog;
  store: Store;
  identity: ServerIdentity;
  devices: DeviceRepository;
  pairing: PairingService;
  representations: MediaRepresentation;
  accounts: AccountRepository;
  sessions: SessionService;
  userSync: UserSyncService;
  uploadIntake: UploadIntakeService;
  uploadModeration: UploadModerationService;
  inbox: InboxService;
  tagCatalog: TagCatalogService;
  trackTags: TrackTagService;
  tagProposals: TagProposalService;
  bootstrap?: BootstrapService;
}

declare module 'fastify' {
  interface FastifyInstance {
    qt: ServerContext;
  }
}
