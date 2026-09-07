import type { UserSyncRepository } from './userSyncRepository.js';
import type {
  MutationResult,
  SyncBootstrap,
  SyncPage,
  UserMutation
} from './syncTypes.js';

export class UserSyncService {
  constructor(private readonly repository: UserSyncRepository) {}

  bootstrap(userId: string): Promise<SyncBootstrap> {
    return this.repository.bootstrap(userId, Date.now());
  }

  changes(userId: string, cursor: number, limit: number): Promise<SyncPage> {
    return this.repository.changes(userId, Math.max(0, cursor), Math.min(500, Math.max(1, limit)));
  }

  async mutate(userId: string, mutations: UserMutation[]): Promise<MutationResult[]> {
    const results: MutationResult[] = [];
    for (const mutation of mutations) {
      results.push(await this.repository.applyFavorite(userId, mutation, Date.now()));
    }
    return results;
  }
}

