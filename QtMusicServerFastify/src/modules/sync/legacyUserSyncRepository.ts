import type { Store } from '../../storage/store.js';
import type { DatabaseShape } from '../../storage/types.js';
import type { UserSyncRepository } from './userSyncRepository.js';
import type {
  FavoriteSyncState,
  MutationResult,
  SyncBootstrap,
  SyncPage,
  UserChange,
  UserMutation
} from './syncTypes.js';

const TOMBSTONE_RETENTION_MS = 30 * 24 * 60 * 60 * 1000;

interface LegacyFavoriteState extends FavoriteSyncState {
  userId: string;
  updatedAtMs: number;
  tombstoneExpiresAtMs: number | null;
}

interface LegacyChange extends UserChange {
  userId: string;
}

interface LegacyMutationReceipt {
  userId: string;
  mutationId: string;
  revision: number;
  createdAtMs: number;
}

type LegacySyncShape = DatabaseShape & {
  userSyncRevisions?: Record<string, number>;
  userSyncFavorites?: LegacyFavoriteState[];
  userChangeLog?: LegacyChange[];
  processedMutations?: LegacyMutationReceipt[];
};

function initialize(data: DatabaseShape): Required<Pick<LegacySyncShape,
  'userSyncRevisions' | 'userSyncFavorites' | 'userChangeLog' | 'processedMutations'>> {
  const sync = data as LegacySyncShape;
  sync.userSyncRevisions ??= {};
  sync.userSyncFavorites ??= [];
  sync.userChangeLog ??= [];
  sync.processedMutations ??= [];
  return sync as Required<Pick<LegacySyncShape,
    'userSyncRevisions' | 'userSyncFavorites' | 'userChangeLog' | 'processedMutations'>>;
}

export class LegacyUserSyncRepository implements UserSyncRepository {
  constructor(private readonly store: Store) {}

  async bootstrap(userId: string, nowMs: number): Promise<SyncBootstrap> {
    return this.store.update((data) => {
      const sync = initialize(data);
      sync.userSyncFavorites = sync.userSyncFavorites.filter((favorite) =>
        favorite.liked || favorite.tombstoneExpiresAtMs == null
        || favorite.tombstoneExpiresAtMs > nowMs);
      return {
        revision: sync.userSyncRevisions[userId] ?? 0,
        favorites: sync.userSyncFavorites
          .filter((favorite) => favorite.userId === userId && favorite.liked)
          .sort((left, right) => left.entityId.localeCompare(right.entityId))
          .map(({ entityId, liked, revision }) => ({ entityId, liked, revision }))
      };
    });
  }

  async changes(userId: string, cursor: number, limit: number): Promise<SyncPage> {
    const data = initialize(await this.store.read());
    const rows = data.userChangeLog
      .filter((change) => change.userId === userId && change.revision > cursor)
      .sort((left, right) => left.revision - right.revision)
      .slice(0, limit + 1);
    const hasMore = rows.length > limit;
    const changes = rows.slice(0, limit).map(({ userId: _, ...change }) => change);
    return {
      fromRevision: cursor,
      toRevision: changes.at(-1)?.revision ?? cursor,
      currentRevision: data.userSyncRevisions[userId] ?? 0,
      hasMore,
      changes
    };
  }

  async applyFavorite(
    userId: string,
    mutation: UserMutation,
    nowMs: number
  ): Promise<MutationResult> {
    return this.store.update((data) => {
      const sync = initialize(data);
      const receipt = sync.processedMutations.find((item) =>
        item.userId === userId && item.mutationId === mutation.mutationId);
      if (receipt) {
        return { mutationId: mutation.mutationId, revision: receipt.revision, duplicate: true };
      }

      const revision = (sync.userSyncRevisions[userId] ?? 0) + 1;
      sync.userSyncRevisions[userId] = revision;
      const existing = sync.userSyncFavorites.find((favorite) =>
        favorite.userId === userId && favorite.entityId === mutation.entityId);
      const state: LegacyFavoriteState = {
        userId,
        entityId: mutation.entityId,
        liked: mutation.payload.liked,
        revision,
        updatedAtMs: nowMs,
        tombstoneExpiresAtMs: mutation.payload.liked ? null : nowMs + TOMBSTONE_RETENTION_MS
      };
      if (existing) Object.assign(existing, state);
      else sync.userSyncFavorites.push(state);
      sync.userChangeLog.push({ ...mutation, userId, revision, changedAtMs: nowMs });
      sync.processedMutations.push({
        userId, mutationId: mutation.mutationId, revision, createdAtMs: nowMs
      });
      sync.userSyncFavorites = sync.userSyncFavorites.filter((favorite) =>
        favorite.liked || favorite.tombstoneExpiresAtMs == null
        || favorite.tombstoneExpiresAtMs > nowMs);
      return { mutationId: mutation.mutationId, revision, duplicate: false };
    });
  }
}

