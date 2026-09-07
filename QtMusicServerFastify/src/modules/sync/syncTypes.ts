export interface UserMutation {
  mutationId: string;
  entity: 'favorite' | 'playlist' | 'playlistItem' | 'history' | 'inboxState';
  operation: 'set';
  entityId: string;
  baseRevision: number;
  payload: Record<string, unknown>;
}

export interface UserChange extends UserMutation {
  revision: number;
  changedAtMs: number;
}

export interface FavoriteSyncState {
  entityId: string;
  liked: boolean;
  revision: number;
}

export interface SyncPage {
  fromRevision: number;
  toRevision: number;
  currentRevision: number;
  hasMore: boolean;
  changes: UserChange[];
}

export interface SyncBootstrap {
  revision: number;
  favorites: FavoriteSyncState[];
  playlists: PlaylistSyncState[];
  playlistItems: PlaylistItemSyncState[];
  history: HistorySyncState[];
  inboxStates: InboxSyncState[];
}

export interface PlaylistSyncState {
  playlistId: string;
  title: string;
  coverUrl: string;
  description: string;
  revision: number;
}

export interface PlaylistItemSyncState {
  itemId: string;
  playlistId: string;
  mediaId: string;
  position: number;
  revision: number;
}

export interface HistorySyncState {
  historyId: string;
  mediaId: string;
  playedAtMs: number;
  positionMs: number;
  revision: number;
}

export interface InboxSyncState {
  messageId: string;
  readAtMs: number | null;
  archivedAtMs: number | null;
  deletedAtMs: number | null;
  revision: number;
}

export interface MutationResult {
  mutationId: string;
  revision: number;
  duplicate: boolean;
}
