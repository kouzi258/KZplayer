import type {
  DatabaseShape,
  FavoriteRecord,
  InboxMessage,
  MusicRecord,
  MusicTagRecord,
  MusicThemeRecord,
  PlaylistRecord,
  PlaylistSongRecord,
  TagRecord,
  ThemeRecord,
  Token,
  UploadRecord,
  User
} from './types.js';

export type StoreScope = 'inbox' | 'playlists' | 'themes' | 'favorites';

export interface Store {
  health(): Promise<boolean>;
  read(scope?: StoreScope): Promise<DatabaseShape>;
  write(data: DatabaseShape): Promise<void>;
  update<T>(mutator: (data: DatabaseShape) => T | Promise<T>, scope?: StoreScope): Promise<T>;
  users(): Promise<User[]>;
  tokens(): Promise<Token[]>;
  music(): Promise<MusicRecord[]>;
  favorites(): Promise<FavoriteRecord[]>;
  inbox(): Promise<InboxMessage[]>;
  uploads(): Promise<UploadRecord[]>;
  themes(): Promise<ThemeRecord[]>;
  musicThemes(): Promise<MusicThemeRecord[]>;
  tags(): Promise<TagRecord[]>;
  musicTags(): Promise<MusicTagRecord[]>;
  playlists(): Promise<PlaylistRecord[]>;
  playlistSongs(): Promise<PlaylistSongRecord[]>;
}
