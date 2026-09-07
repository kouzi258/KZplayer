import type {
  MutationResult,
  SyncBootstrap,
  SyncPage,
  UserMutation
} from './syncTypes.js';

export interface UserSyncRepository {
  bootstrap(userId: string, nowMs: number): Promise<SyncBootstrap>;
  changes(userId: string, cursor: number, limit: number): Promise<SyncPage>;
  applyFavorite(
    userId: string,
    mutation: UserMutation,
    nowMs: number
  ): Promise<MutationResult>;
}

