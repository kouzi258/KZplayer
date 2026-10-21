import type { Store } from '../../storage/store.js';
import type { DatabaseShape } from '../../storage/types.js';
import type { UserSyncRepository } from './userSyncRepository.js';
import type {
  FavoriteSyncState,
  HistorySyncState,
  InboxSyncState,
  MutationResult,
  PlaylistItemSyncState,
  PlaylistSyncState,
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

type LegacyPlaylistState = PlaylistSyncState & { userId: string; deleted: boolean };
type LegacyPlaylistItemState = PlaylistItemSyncState & { userId: string; deleted: boolean };
type LegacyHistoryState = HistorySyncState & { userId: string };
type LegacyInboxState = InboxSyncState & { userId: string };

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
  userSyncPlaylists?: LegacyPlaylistState[];
  userSyncPlaylistItems?: LegacyPlaylistItemState[];
  userPlayHistory?: LegacyHistoryState[];
  inboxUserStates?: LegacyInboxState[];
  userChangeLog?: LegacyChange[];
  processedMutations?: LegacyMutationReceipt[];
};

function initialize(data: DatabaseShape): Required<Pick<LegacySyncShape,
  'userSyncRevisions' | 'userSyncFavorites' | 'userSyncPlaylists'
  | 'userSyncPlaylistItems' | 'userPlayHistory' | 'inboxUserStates'
  | 'userChangeLog' | 'processedMutations'>> {
  const sync = data as LegacySyncShape;
  sync.userSyncRevisions ??= {};
  sync.userSyncFavorites ??= [];
  sync.userSyncPlaylists ??= [];
  sync.userSyncPlaylistItems ??= [];
  sync.userPlayHistory ??= [];
  sync.inboxUserStates ??= [];
  sync.userChangeLog ??= [];
  sync.processedMutations ??= [];
  return sync as Required<Pick<LegacySyncShape,
    'userSyncRevisions' | 'userSyncFavorites' | 'userSyncPlaylists'
    | 'userSyncPlaylistItems' | 'userPlayHistory' | 'inboxUserStates'
    | 'userChangeLog' | 'processedMutations'>>;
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
          .map(({ entityId, liked, revision }) => ({ entityId, liked, revision })),
        playlists: sync.userSyncPlaylists
          .filter((item) => item.userId === userId && !item.deleted)
          .map(({ userId: _, deleted: __, ...item }) => item),
        playlistItems: sync.userSyncPlaylistItems
          .filter((item) => item.userId === userId && !item.deleted)
          .sort((left, right) => left.position - right.position)
          .map(({ userId: _, deleted: __, ...item }) => item),
        history: sync.userPlayHistory
          .filter((item) => item.userId === userId)
          .sort((left, right) => right.playedAtMs - left.playedAtMs)
          .map(({ userId: _, ...item }) => item),
        inboxStates: sync.inboxUserStates
          .filter((item) => item.userId === userId)
          .map(({ userId: _, ...item }) => item)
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

  async applyMutation(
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
      if (mutation.entity === 'favorite') {
        const liked = Boolean(mutation.payload.liked);
        const state: LegacyFavoriteState = {
          userId, entityId: mutation.entityId, liked, revision, updatedAtMs: nowMs,
          tombstoneExpiresAtMs: liked ? null : nowMs + TOMBSTONE_RETENTION_MS
        };
        this.upsert(sync.userSyncFavorites, state, (item) =>
          item.userId === userId && item.entityId === mutation.entityId);
      } else if (mutation.entity === 'playlist') {
        const state: LegacyPlaylistState = {
          userId, playlistId: mutation.entityId,
          title: String(mutation.payload.title ?? ''),
          coverUrl: String(mutation.payload.coverUrl ?? ''),
          description: String(mutation.payload.description ?? ''),
          deleted: Boolean(mutation.payload.deleted), revision
        };
        this.upsert(sync.userSyncPlaylists, state, (item) =>
          item.userId === userId && item.playlistId === mutation.entityId);
      } else if (mutation.entity === 'playlistItem') {
        const state: LegacyPlaylistItemState = {
          userId, itemId: mutation.entityId,
          playlistId: String(mutation.payload.playlistId),
          mediaId: String(mutation.payload.mediaId),
          position: Number(mutation.payload.position),
          deleted: Boolean(mutation.payload.deleted), revision
        };
        this.upsert(sync.userSyncPlaylistItems, state, (item) =>
          item.userId === userId && item.itemId === mutation.entityId);
      } else if (mutation.entity === 'history') {
        const state: LegacyHistoryState = {
          userId, historyId: mutation.entityId,
          mediaId: String(mutation.payload.mediaId),
          playedAtMs: Number(mutation.payload.playedAtMs),
          positionMs: Number(mutation.payload.positionMs ?? 0), revision
        };
        this.upsert(sync.userPlayHistory, state, (item) =>
          item.userId === userId && item.historyId === mutation.entityId);
        const own = sync.userPlayHistory
          .filter((item) => item.userId === userId)
          .sort((left, right) => right.playedAtMs - left.playedAtMs)
          .slice(0, 500);
        sync.userPlayHistory = sync.userPlayHistory
          .filter((item) => item.userId !== userId).concat(own);
      } else {
        const state: LegacyInboxState = {
          userId, messageId: mutation.entityId,
          readAtMs: mutation.payload.readAtMs == null ? null : Number(mutation.payload.readAtMs),
          archivedAtMs: mutation.payload.archivedAtMs == null
            ? null : Number(mutation.payload.archivedAtMs),
          deletedAtMs: mutation.payload.deletedAtMs == null
            ? null : Number(mutation.payload.deletedAtMs),
          revision
        };
        this.upsert(sync.inboxUserStates, state, (item) =>
          item.userId === userId && item.messageId === mutation.entityId);
      }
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

  private upsert<T>(rows: T[], value: T, matches: (row: T) => boolean): void {
    const existing = rows.find(matches);
    if (existing) Object.assign(existing as object, value);
    else rows.push(value);
  }
}
