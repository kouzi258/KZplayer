export interface User {
  userId: string;
  username: string;
  passwordHash: string;
  nickname: string;
  email: string;
  phone: string;
  createdAt: string;
}

export interface Token {
  token: string;
  userId: string;
  createdAt: string;
}

export interface MusicRecord {
  musicId: string;
  title: string;
  artist: string;
  album: string;
  duration: number;
  fileName: string;
  streamUrl: string;
  downloadUrl: string;
  coverUrl: string;
  lyricUrl: string;
  quality: string;
  createdAt: string;
}

export interface TagRecord {
  tagKey: string;
  title: string;
  normalizedTitle?: string;
  description: string;
  color: string;
  status?: 'active' | 'disabled' | 'merged';
  createdByAccountId?: string;
  mergedIntoTagKey?: string;
  createdAt: string;
  updatedAt: string;
}

export interface MusicTagRecord {
  musicId: string;
  tagKey: string;
  prominence?: 'primary' | 'secondary';
  weight: number;
  source?: 'moderation' | 'administrator' | 'migration';
  createdAt: string;
  updatedAt?: string;
}

export interface TagAliasRecord {
  aliasNormalized: string;
  tagKey: string;
  displayTitle: string;
  createdByAccountId: string;
  createdAt: string;
}

export interface TagProposalRecord {
  proposalId: string;
  operationId: string;
  proposerAccountId: string;
  uploadId: string;
  musicId: string;
  enteredTitle: string;
  normalizedTitle: string;
  requestedProminence: 'primary' | 'secondary';
  state: 'pending' | 'accepted' | 'merged' | 'rejected' | 'cancelled';
  resolvedTagKey: string;
  reviewerAccountId: string;
  reason: string;
  createdAt: string;
  updatedAt: string;
}

export interface FavoriteRecord extends MusicRecord {
  userId: string;
  scope: string;
  musicUrl: string;
}

export interface InboxMessage {
  messageId: string;
  sender: string;
  subject: string;
  body: string;
  category: string;
  recipientScope: 'broadcast' | 'private';
  recipientUserId: string;
  payload: Record<string, unknown>;
  expireAt: string;
  createdAt: string;
}

export interface UploadRecord {
  uploadId: string;
  userId: string;
  username: string;
  originalName: string;
  storedName: string;
  size: number;
  status: string;
  createdAt: string;
  updatedAt?: string;
  reviewerUserId?: string;
  reviewDetail?: string;
  publishedMediaId?: string;
  currentOperationId?: string;
}

export interface UploadOperationRecord {
  operationId: string;
  uploadId: string;
  state: string;
  detail: string;
  completedAt: string;
}

export interface ThemeRecord {
  themeKey: string;
  title: string;
  keyword: string;
  coverUrl: string;
  description: string;
  sortOrder: number;
  enabled: boolean;
  createdAt: string;
}

export interface MusicThemeRecord {
  musicId: string;
  themeKey: string;
  weight: number;
  createdAt: string;
}

export interface PlaylistRecord {
  playlistId: string;
  userId: string;
  title: string;
  coverUrl: string;
  description: string;
  isPublic: boolean;
  sortOrder: number;
  createdAt: string;
  updatedAt: string;
}

export interface PlaylistSongRecord {
  playlistId: string;
  musicId: string;
  position: number;
  createdAt: string;
}

export interface DatabaseShape {
  users: User[];
  tokens: Token[];
  music: MusicRecord[];
  favorites: FavoriteRecord[];
  inbox: InboxMessage[];
  uploads: UploadRecord[];
  uploadOperations?: UploadOperationRecord[];
  themes: ThemeRecord[];
  musicThemes: MusicThemeRecord[];
  tags: TagRecord[];
  musicTags: MusicTagRecord[];
  tagAliases: TagAliasRecord[];
  tagProposals: TagProposalRecord[];
  playlists: PlaylistRecord[];
  playlistSongs: PlaylistSongRecord[];
}
