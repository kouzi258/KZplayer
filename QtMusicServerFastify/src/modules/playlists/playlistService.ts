import { id } from '../../core/ids.js';
import { nowIso } from '../../core/time.js';
import type { AppConfig } from '../../core/config.js';
import type { Store } from '../../storage/store.js';
import type { MediaCatalog } from '../../catalog/mediaCatalog.js';
import type { CatalogTrack } from '../../catalog/catalogTypes.js';
import type { PlaylistRecord } from '../../storage/types.js';

export class PlaylistService {
  constructor(
    private readonly store: Store,
    private readonly config: AppConfig,
    private readonly catalog: MediaCatalog
  ) {}

  async list(userId: string, includePublic: boolean): Promise<PlaylistRecord[]> {
    return (await this.store.playlists())
      .filter((playlist) => playlist.userId === userId || (includePublic && playlist.isPublic))
      .sort((a, b) => a.sortOrder - b.sortOrder || b.updatedAt.localeCompare(a.updatedAt));
  }

  async create(input: {
    userId: string;
    title: string;
    coverUrl?: string;
    description?: string;
    isPublic?: boolean;
  }): Promise<PlaylistRecord> {
    const title = input.title.trim();
    if (!title) throw new Error('playlist title is required');
    const at = nowIso();
    const playlist: PlaylistRecord = {
      playlistId: id('pl'),
      userId: input.userId.trim(),
      title,
      coverUrl: input.coverUrl ?? '',
      description: input.description ?? '',
      isPublic: input.isPublic ?? false,
      sortOrder: 0,
      createdAt: at,
      updatedAt: at
    };
    await this.store.update((data) => {
      data.playlists.push(playlist);
    }, 'playlists');
    return playlist;
  }

  async update(input: {
    playlistId: string;
    userId?: string;
    title?: string;
    coverUrl?: string;
    description?: string;
    isPublic?: boolean;
    sortOrder?: number;
  }): Promise<PlaylistRecord> {
    let result: PlaylistRecord | undefined;
    await this.store.update((data) => {
      const playlist = data.playlists.find((item) => item.playlistId === input.playlistId);
      if (!playlist) throw new Error('playlist not found');
      if (input.userId !== undefined) playlist.userId = input.userId;
      if (input.title !== undefined && input.title.trim()) playlist.title = input.title.trim();
      if (input.coverUrl !== undefined) playlist.coverUrl = input.coverUrl;
      if (input.description !== undefined) playlist.description = input.description;
      if (input.isPublic !== undefined) playlist.isPublic = input.isPublic;
      if (input.sortOrder !== undefined) playlist.sortOrder = input.sortOrder;
      playlist.updatedAt = nowIso();
      result = playlist;
    }, 'playlists');
    return result!;
  }

  async remove(playlistId: string): Promise<void> {
    await this.store.update((data) => {
      data.playlists = data.playlists.filter((playlist) => playlist.playlistId !== playlistId);
      data.playlistSongs = data.playlistSongs.filter((song) => song.playlistId !== playlistId);
    }, 'playlists');
  }

  async songs(playlistId: string): Promise<CatalogTrack[]> {
    const data = await this.store.read('playlists');
    const playlistExists = data.playlists.some((playlist) => playlist.playlistId === playlistId);
    if (!playlistExists) throw new Error('playlist not found');
    const ids = data.playlistSongs
      .filter((link) => link.playlistId === playlistId)
      .sort((a, b) => a.position - b.position)
      .map((link) => link.musicId);
    return this.catalog.findMany(ids);
  }

  async addSong(playlistId: string, musicId: string, position?: number): Promise<void> {
    if (!await this.catalog.findById(musicId)) throw new Error('music not found');
    await this.store.update((data) => {
      const playlist = data.playlists.find((item) => item.playlistId === playlistId);
      if (!playlist) throw new Error('playlist not found');
      data.playlistSongs = data.playlistSongs.filter(
        (item) => !(item.playlistId === playlistId && item.musicId === musicId)
      );
      const nextPosition = position ?? data.playlistSongs
        .filter((item) => item.playlistId === playlistId)
        .reduce((max, item) => Math.max(max, item.position), -1) + 1;
      data.playlistSongs.push({ playlistId, musicId, position: nextPosition, createdAt: nowIso() });
      playlist.updatedAt = nowIso();
    }, 'playlists');
  }

  async removeSong(playlistId: string, musicId: string): Promise<void> {
    await this.store.update((data) => {
      data.playlistSongs = data.playlistSongs.filter(
        (item) => !(item.playlistId === playlistId && item.musicId === musicId)
      );
      const playlist = data.playlists.find((item) => item.playlistId === playlistId);
      if (playlist) playlist.updatedAt = nowIso();
    }, 'playlists');
  }

  playlistPayload(playlist: PlaylistRecord, songCount = 0): Record<string, unknown> {
    return {
      playlist_id: playlist.playlistId,
      user_id: playlist.userId,
      title: playlist.title,
      cover_url: this.absolute(playlist.coverUrl),
      description: playlist.description,
      is_public: playlist.isPublic,
      sort_order: playlist.sortOrder,
      song_count: songCount,
      created_at: playlist.createdAt,
      updated_at: playlist.updatedAt
    };
  }

  private absolute(path: string): string {
    if (!path) return '';
    if (path.startsWith('http://') || path.startsWith('https://')) return path;
    return `${this.config.publicBaseUrl}${path}`;
  }
}
