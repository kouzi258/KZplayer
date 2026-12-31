import { nowIso } from '../../core/time.js';
import type { Store } from '../../storage/store.js';
import type { FavoriteRecord } from '../../storage/types.js';

export class FavoriteService {
  constructor(private readonly store: Store) {}

  async list(userId: string, scope: string, limit: number, offset: number): Promise<FavoriteRecord[]> {
    return (await this.store.favorites())
      .filter((item) => item.userId === userId && item.scope === scope)
      .sort((a, b) => b.createdAt.localeCompare(a.createdAt))
      .slice(offset, offset + limit);
  }

  async add(input: Record<string, unknown>): Promise<void> {
    const userId = String(input.user_id ?? '').trim();
    const musicId = String(input.music_id ?? '').trim();
    const scope = String(input.scope ?? 'favorite').trim() || 'favorite';
    if (!userId || !musicId) throw new Error('user_id and music_id required');

    await this.store.update((data) => {
      data.favorites = data.favorites.filter(
        (item) => !(item.userId === userId && item.scope === scope && item.musicId === musicId)
      );
      data.favorites.push({
        userId,
        scope,
        musicId,
        title: String(input.title ?? ''),
        artist: String(input.artist ?? ''),
        album: String(input.album ?? ''),
        duration: Number(input.duration_ms ?? input.duration ?? 0),
        fileName: '',
        streamUrl: String(input.stream_url ?? ''),
        musicUrl: String(input.music_url ?? input.stream_url ?? ''),
        downloadUrl: String(input.download_url ?? ''),
        coverUrl: String(input.cover_url ?? ''),
        lyricUrl: String(input.lyric_url ?? ''),
        quality: String(input.quality ?? ''),
        createdAt: nowIso()
      });
    }, 'favorites');
  }

  async remove(userId: string, scope: string, musicId: string): Promise<void> {
    await this.store.update((data) => {
      data.favorites = data.favorites.filter(
        (item) => !(item.userId === userId && item.scope === scope && item.musicId === musicId)
      );
    }, 'favorites');
  }
}
