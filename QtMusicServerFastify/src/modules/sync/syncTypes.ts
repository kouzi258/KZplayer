export interface UserMutation {
  mutationId: string;
  entity: 'favorite';
  operation: 'set';
  entityId: string;
  baseRevision: number;
  payload: { liked: boolean };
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
}

export interface MutationResult {
  mutationId: string;
  revision: number;
  duplicate: boolean;
}

