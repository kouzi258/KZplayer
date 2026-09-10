import mysql, { type Pool, type PoolConnection, type RowDataPacket } from 'mysql2/promise';
import type { MySqlConfig } from '../../core/config.js';
import type { Store } from '../store.js';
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
  UploadOperationRecord,
  UploadRecord,
  User
} from '../types.js';
import { schemaStatements } from './schema.js';

type AnyRow = RowDataPacket & Record<string, unknown>;

const empty: DatabaseShape = {
  users: [],
  tokens: [],
  music: [],
  favorites: [],
  inbox: [],
  uploads: [],
  uploadOperations: [],
  themes: [],
  musicThemes: [],
  tags: [],
  musicTags: [],
  playlists: [],
  playlistSongs: []
};

export class MySqlStore implements Store {
  private pool: Pool | null = null;
  private writeQueue = Promise.resolve();

  constructor(private readonly config: MySqlConfig) {}

  async initialize(): Promise<void> {
    await this.ensureDatabase();
    this.pool = mysql.createPool({
      host: this.config.host,
      port: this.config.port,
      user: this.config.user,
      password: this.config.password,
      database: this.config.database,
      connectionLimit: this.config.connectionLimit,
      waitForConnections: true,
      dateStrings: true
    });
    for (const statement of schemaStatements) {
      await this.pool.execute(statement);
    }
    if (this.config.repairDanglingLinks) {
      await this.repairDanglingLinks();
    }
  }

  async close(): Promise<void> {
    await this.writeQueue;
    const pool = this.pool;
    this.pool = null;
    await pool?.end();
  }

  connectionPool(): Pool {
    return this.requirePool();
  }

  async health(): Promise<boolean> {
    try {
      await this.requirePool().query({ sql: 'SELECT 1', timeout: 2000 });
      return true;
    } catch {
      return false;
    }
  }

  async read(): Promise<DatabaseShape> {
    const pool = this.requirePool();
    if (this.config.repairDanglingLinks) {
      await this.repairDanglingLinks();
    }
    const [
      users,
      tokens,
      music,
      favorites,
      inbox,
      uploads,
      uploadOperations,
      themes,
      musicThemes,
      tags,
      musicTags,
      playlists,
      playlistSongs
    ] = await Promise.all([
      pool.query<AnyRow[]>('SELECT * FROM users'),
      pool.query<AnyRow[]>('SELECT * FROM user_tokens'),
      pool.query<AnyRow[]>('SELECT * FROM songs'),
      pool.query<AnyRow[]>('SELECT * FROM user_favorites'),
      pool.query<AnyRow[]>('SELECT * FROM inbox_messages'),
      pool.query<AnyRow[]>('SELECT * FROM uploads'),
      pool.query<AnyRow[]>('SELECT * FROM upload_operations'),
      pool.query<AnyRow[]>('SELECT * FROM themes'),
      pool.query<AnyRow[]>('SELECT * FROM music_themes'),
      pool.query<AnyRow[]>('SELECT * FROM tags'),
      pool.query<AnyRow[]>('SELECT * FROM song_tags'),
      pool.query<AnyRow[]>('SELECT * FROM playlists'),
      pool.query<AnyRow[]>('SELECT * FROM playlist_songs')
    ]);

    return this.cleanShape({
      users: users[0].map((row) => this.mapUser(row)),
      tokens: tokens[0].map((row) => this.mapToken(row)),
      music: music[0].map((row) => this.mapMusic(row)),
      favorites: favorites[0].map((row) => this.mapFavorite(row)),
      inbox: inbox[0].map((row) => this.mapInboxMessage(row)),
      uploads: uploads[0].map((row) => this.mapUpload(row)),
      uploadOperations: uploadOperations[0].map((row) => this.mapUploadOperation(row)),
      themes: themes[0].map((row) => this.mapTheme(row)),
      musicThemes: musicThemes[0].map((row) => this.mapMusicTheme(row)),
      tags: tags[0].map((row) => this.mapTag(row)),
      musicTags: musicTags[0].map((row) => this.mapMusicTag(row)),
      playlists: playlists[0].map((row) => this.mapPlaylist(row)),
      playlistSongs: playlistSongs[0].map((row) => this.mapPlaylistSong(row))
    });
  }

  async write(data: DatabaseShape): Promise<void> {
    const pool = this.requirePool();
    const clean = this.cleanShape(data);
    const connection = await pool.getConnection();
    try {
      await connection.beginTransaction();
      await this.clear(connection);
      await this.insertUsers(connection, clean.users);
      await this.insertTokens(connection, clean.tokens);
      await this.insertMusic(connection, clean.music);
      await this.insertTags(connection, clean.tags);
      await this.insertMusicTags(connection, clean.musicTags);
      await this.insertFavorites(connection, clean.favorites);
      await this.insertPlaylists(connection, clean.playlists);
      await this.insertPlaylistSongs(connection, clean.playlistSongs);
      await this.insertInbox(connection, clean.inbox);
      await this.insertUploads(connection, clean.uploads);
      await this.insertUploadOperations(connection, clean.uploadOperations ?? []);
      await this.insertThemes(connection, clean.themes);
      await this.insertMusicThemes(connection, clean.musicThemes);
      await connection.commit();
    } catch (error) {
      await connection.rollback();
      throw error;
    } finally {
      connection.release();
    }
  }

  async update<T>(mutator: (data: DatabaseShape) => T | Promise<T>): Promise<T> {
    const next = this.writeQueue.then(async () => {
      const data = await this.read();
      const result = await mutator(data);
      await this.write(data);
      return result;
    });
    this.writeQueue = next.then(() => undefined, () => undefined);
    return next;
  }

  async users() { return (await this.read()).users; }
  async tokens() { return (await this.read()).tokens; }
  async music() { return (await this.read()).music; }
  async favorites() { return (await this.read()).favorites; }
  async inbox() { return (await this.read()).inbox; }
  async uploads() { return (await this.read()).uploads; }
  async themes() { return (await this.read()).themes; }
  async musicThemes() { return (await this.read()).musicThemes; }
  async tags() { return (await this.read()).tags; }
  async musicTags() { return (await this.read()).musicTags; }
  async playlists() { return (await this.read()).playlists; }
  async playlistSongs() { return (await this.read()).playlistSongs; }

  private async ensureDatabase(): Promise<void> {
    if (!/^[A-Za-z0-9_$]+$/.test(this.config.database)) {
      throw new Error(`Invalid MySQL database name: ${this.config.database}`);
    }
    const connection = await mysql.createConnection({
      host: this.config.host,
      port: this.config.port,
      user: this.config.user,
      password: this.config.password
    });
    try {
      await connection.query(
        `CREATE DATABASE IF NOT EXISTS \`${this.config.database}\` CHARACTER SET utf8mb4 COLLATE utf8mb4_unicode_ci`
      );
    } finally {
      await connection.end();
    }
  }

  private requirePool(): Pool {
    if (!this.pool) {
      throw new Error('MySQL store has not been initialized');
    }
    return this.pool;
  }

  private async repairDanglingLinks(): Promise<void> {
    const pool = this.requirePool();
    await pool.execute(
      `DELETE st FROM song_tags st
       LEFT JOIN tags t ON t.tag_key = st.tag_key
       WHERE t.tag_key IS NULL`
    );
    await pool.execute(
      `DELETE mt FROM music_themes mt
       LEFT JOIN themes t ON t.theme_key = mt.theme_key
       WHERE t.theme_key IS NULL`
    );
    await pool.execute(
      `DELETE ps FROM playlist_songs ps
       LEFT JOIN playlists p ON p.playlist_id = ps.playlist_id
       WHERE p.playlist_id IS NULL`
    );
  }

  private cleanShape(data: DatabaseShape): DatabaseShape {
    const tagKeys = new Set((data.tags ?? []).map((item) => item.tagKey));
    const themeKeys = new Set((data.themes ?? []).map((item) => item.themeKey));
    const playlistIds = new Set((data.playlists ?? []).map((item) => item.playlistId));
    return {
      ...empty,
      ...data,
      tags: (data.tags ?? []).map((tag) => ({
        ...tag,
        description: tag.description ?? '',
        color: tag.color ?? '',
        updatedAt: tag.updatedAt || tag.createdAt
      })),
      musicTags: (data.musicTags ?? []).filter((link) => tagKeys.has(link.tagKey)),
      musicThemes: (data.musicThemes ?? []).filter((link) => themeKeys.has(link.themeKey)),
      playlistSongs: (data.playlistSongs ?? []).filter((link) =>
        playlistIds.has(link.playlistId))
    };
  }

  private async clear(connection: PoolConnection): Promise<void> {
    for (const table of [
      'song_tags',
      'music_themes',
      'playlist_songs',
      'user_favorites',
      'user_tokens',
      'inbox_messages',
      'upload_operations',
      'uploads',
      'tags',
      'themes',
      'playlists',
      'songs',
      'users'
    ]) {
      await connection.execute(`DELETE FROM ${table}`);
    }
  }

  private async insertUsers(connection: PoolConnection, rows: User[]): Promise<void> {
    for (const row of rows) {
      await connection.execute(
        `INSERT INTO users (user_id, username, password_hash, nickname, email, phone, created_at)
         VALUES (?, ?, ?, ?, ?, ?, ?)`,
        [row.userId, row.username, row.passwordHash, row.nickname, row.email, row.phone, mysqlDate(row.createdAt)]
      );
    }
  }

  private async insertTokens(connection: PoolConnection, rows: Token[]): Promise<void> {
    for (const row of rows) {
      await connection.execute(
        'INSERT INTO user_tokens (token, user_id, created_at) VALUES (?, ?, ?)',
        [row.token, row.userId, mysqlDate(row.createdAt)]
      );
    }
  }

  private async insertMusic(connection: PoolConnection, rows: MusicRecord[]): Promise<void> {
    for (const row of rows) {
      await connection.execute(
        `INSERT INTO songs
         (music_id, title, artist, album, duration, file_name, stream_url, download_url, cover_url, lyric_url, quality, created_at)
         VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)`,
        [
          row.musicId,
          row.title,
          row.artist,
          row.album,
          row.duration,
          row.fileName,
          row.streamUrl,
          row.downloadUrl,
          row.coverUrl,
          row.lyricUrl,
          row.quality,
          mysqlDate(row.createdAt)
        ]
      );
    }
  }

  private async insertTags(connection: PoolConnection, rows: TagRecord[]): Promise<void> {
    for (const row of rows) {
      await connection.execute(
        `INSERT INTO tags (tag_key, title, description, color, created_at, updated_at)
         VALUES (?, ?, ?, ?, ?, ?)`,
        [row.tagKey, row.title, row.description, row.color, mysqlDate(row.createdAt), mysqlDate(row.updatedAt)]
      );
    }
  }

  private async insertMusicTags(connection: PoolConnection, rows: MusicTagRecord[]): Promise<void> {
    for (const row of rows) {
      await connection.execute(
        'INSERT INTO song_tags (music_id, tag_key, weight, created_at) VALUES (?, ?, ?, ?)',
        [row.musicId, row.tagKey, row.weight, mysqlDate(row.createdAt)]
      );
    }
  }

  private async insertFavorites(connection: PoolConnection, rows: FavoriteRecord[]): Promise<void> {
    for (const row of rows) {
      await connection.execute(
        `INSERT INTO user_favorites
         (user_id, music_id, scope, title, artist, album, duration, file_name, stream_url, download_url, cover_url, lyric_url, quality, music_url, created_at)
         VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)`,
        [
          row.userId,
          row.musicId,
          row.scope,
          row.title,
          row.artist,
          row.album,
          row.duration,
          row.fileName,
          row.streamUrl,
          row.downloadUrl,
          row.coverUrl,
          row.lyricUrl,
          row.quality,
          row.musicUrl,
          mysqlDate(row.createdAt)
        ]
      );
    }
  }

  private async insertPlaylists(connection: PoolConnection, rows: PlaylistRecord[]): Promise<void> {
    for (const row of rows) {
      await connection.execute(
        `INSERT INTO playlists
         (playlist_id, user_id, title, cover_url, description, is_public, sort_order, created_at, updated_at)
         VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)`,
        [
          row.playlistId,
          row.userId,
          row.title,
          row.coverUrl,
          row.description,
          row.isPublic ? 1 : 0,
          row.sortOrder,
          mysqlDate(row.createdAt),
          mysqlDate(row.updatedAt)
        ]
      );
    }
  }

  private async insertPlaylistSongs(connection: PoolConnection, rows: PlaylistSongRecord[]): Promise<void> {
    for (const row of rows) {
      await connection.execute(
        'INSERT INTO playlist_songs (playlist_id, music_id, position, created_at) VALUES (?, ?, ?, ?)',
        [row.playlistId, row.musicId, row.position, mysqlDate(row.createdAt)]
      );
    }
  }

  private async insertInbox(connection: PoolConnection, rows: InboxMessage[]): Promise<void> {
    for (const row of rows) {
      await connection.execute(
        `INSERT INTO inbox_messages
         (message_id, sender, subject, body, category, recipient_scope, recipient_user_id, payload, expire_at, created_at)
         VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)`,
        [
          row.messageId,
          row.sender,
          row.subject,
          row.body,
          row.category,
          row.recipientScope,
          row.recipientUserId,
          JSON.stringify(row.payload ?? {}),
          row.expireAt ? mysqlDate(row.expireAt) : null,
          mysqlDate(row.createdAt)
        ]
      );
    }
  }

  private async insertUploads(connection: PoolConnection, rows: UploadRecord[]): Promise<void> {
    for (const row of rows) {
      await connection.execute(
        `INSERT INTO uploads
         (upload_id, user_id, username, original_name, stored_name, size, status,
          created_at, updated_at, reviewer_user_id, review_detail,
          published_media_id, current_operation_id)
         VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)`,
        [row.uploadId, row.userId, row.username, row.originalName, row.storedName,
         row.size, row.status, mysqlDate(row.createdAt),
         mysqlDate(row.updatedAt || row.createdAt), row.reviewerUserId ?? '',
         row.reviewDetail ?? '', row.publishedMediaId ?? '',
         row.currentOperationId || null]
      );
    }
  }

  private async insertUploadOperations(
    connection: PoolConnection,
    rows: UploadOperationRecord[]
  ): Promise<void> {
    for (const row of rows) {
      await connection.execute(
        `INSERT INTO upload_operations
         (operation_id, upload_id, state, detail, completed_at)
         VALUES (?, ?, ?, ?, ?)`,
        [row.operationId, row.uploadId, row.state, row.detail,
         mysqlDate(row.completedAt)]
      );
    }
  }

  private async insertThemes(connection: PoolConnection, rows: ThemeRecord[]): Promise<void> {
    for (const row of rows) {
      await connection.execute(
        `INSERT INTO themes (theme_key, title, keyword, cover_url, description, sort_order, enabled, created_at)
         VALUES (?, ?, ?, ?, ?, ?, ?, ?)`,
        [row.themeKey, row.title, row.keyword, row.coverUrl, row.description, row.sortOrder, row.enabled ? 1 : 0, mysqlDate(row.createdAt)]
      );
    }
  }

  private async insertMusicThemes(connection: PoolConnection, rows: MusicThemeRecord[]): Promise<void> {
    for (const row of rows) {
      await connection.execute(
        'INSERT INTO music_themes (music_id, theme_key, weight, created_at) VALUES (?, ?, ?, ?)',
        [row.musicId, row.themeKey, row.weight, mysqlDate(row.createdAt)]
      );
    }
  }

  private mapUser(row: AnyRow): User {
    return {
      userId: String(row.user_id),
      username: String(row.username),
      passwordHash: String(row.password_hash),
      nickname: String(row.nickname ?? ''),
      email: String(row.email ?? ''),
      phone: String(row.phone ?? ''),
      createdAt: String(row.created_at)
    };
  }

  private mapToken(row: AnyRow): Token {
    return { token: String(row.token), userId: String(row.user_id), createdAt: String(row.created_at) };
  }

  private mapMusic(row: AnyRow): MusicRecord {
    return {
      musicId: String(row.music_id),
      title: String(row.title),
      artist: String(row.artist ?? ''),
      album: String(row.album ?? ''),
      duration: Number(row.duration ?? 0),
      fileName: String(row.file_name ?? ''),
      streamUrl: String(row.stream_url ?? ''),
      downloadUrl: String(row.download_url ?? ''),
      coverUrl: String(row.cover_url ?? ''),
      lyricUrl: String(row.lyric_url ?? ''),
      quality: String(row.quality ?? ''),
      createdAt: String(row.created_at)
    };
  }

  private mapFavorite(row: AnyRow): FavoriteRecord {
    return {
      ...this.mapMusic(row),
      userId: String(row.user_id),
      scope: String(row.scope ?? 'music'),
      musicUrl: String(row.music_url ?? row.stream_url ?? '')
    };
  }

  private mapInboxMessage(row: AnyRow): InboxMessage {
    return {
      messageId: String(row.message_id),
      sender: String(row.sender ?? ''),
      subject: String(row.subject),
      body: String(row.body),
      category: String(row.category ?? ''),
      recipientScope: row.recipient_scope === 'private' ? 'private' : 'broadcast',
      recipientUserId: String(row.recipient_user_id ?? ''),
      payload: parsePayload(row.payload),
      expireAt: row.expire_at ? String(row.expire_at) : '',
      createdAt: String(row.created_at)
    };
  }

  private mapUpload(row: AnyRow): UploadRecord {
    return {
      uploadId: String(row.upload_id),
      userId: String(row.user_id ?? ''),
      username: String(row.username ?? ''),
      originalName: String(row.original_name),
      storedName: String(row.stored_name),
      size: Number(row.size ?? 0),
      status: String(row.status ?? ''),
      createdAt: String(row.created_at),
      updatedAt: String(row.updated_at ?? row.created_at),
      reviewerUserId: String(row.reviewer_user_id ?? ''),
      reviewDetail: String(row.review_detail ?? ''),
      publishedMediaId: String(row.published_media_id ?? ''),
      currentOperationId: row.current_operation_id
        ? String(row.current_operation_id) : undefined
    };
  }

  private mapUploadOperation(row: AnyRow): UploadOperationRecord {
    return {
      operationId: String(row.operation_id),
      uploadId: String(row.upload_id),
      state: String(row.state),
      detail: String(row.detail ?? ''),
      completedAt: String(row.completed_at)
    };
  }

  private mapTheme(row: AnyRow): ThemeRecord {
    return {
      themeKey: String(row.theme_key),
      title: String(row.title),
      keyword: String(row.keyword ?? ''),
      coverUrl: String(row.cover_url ?? ''),
      description: String(row.description ?? ''),
      sortOrder: Number(row.sort_order ?? 0),
      enabled: Boolean(row.enabled),
      createdAt: String(row.created_at)
    };
  }

  private mapMusicTheme(row: AnyRow): MusicThemeRecord {
    return {
      musicId: String(row.music_id),
      themeKey: String(row.theme_key),
      weight: Number(row.weight ?? 0),
      createdAt: String(row.created_at)
    };
  }

  private mapTag(row: AnyRow): TagRecord {
    return {
      tagKey: String(row.tag_key),
      title: String(row.title),
      description: String(row.description ?? ''),
      color: String(row.color ?? ''),
      createdAt: String(row.created_at),
      updatedAt: String(row.updated_at ?? row.created_at)
    };
  }

  private mapMusicTag(row: AnyRow): MusicTagRecord {
    return {
      musicId: String(row.music_id),
      tagKey: String(row.tag_key),
      weight: Number(row.weight ?? 0),
      createdAt: String(row.created_at)
    };
  }

  private mapPlaylist(row: AnyRow): PlaylistRecord {
    return {
      playlistId: String(row.playlist_id),
      userId: String(row.user_id ?? ''),
      title: String(row.title),
      coverUrl: String(row.cover_url ?? ''),
      description: String(row.description ?? ''),
      isPublic: Boolean(row.is_public),
      sortOrder: Number(row.sort_order ?? 0),
      createdAt: String(row.created_at),
      updatedAt: String(row.updated_at ?? row.created_at)
    };
  }

  private mapPlaylistSong(row: AnyRow): PlaylistSongRecord {
    return {
      playlistId: String(row.playlist_id),
      musicId: String(row.music_id),
      position: Number(row.position ?? 0),
      createdAt: String(row.created_at)
    };
  }
}

function parsePayload(value: unknown): Record<string, unknown> {
  if (!value) return {};
  if (typeof value === 'object') return value as Record<string, unknown>;
  try {
    return JSON.parse(String(value)) as Record<string, unknown>;
  } catch {
    return {};
  }
}

function mysqlDate(value: string): string {
  return value.replace('T', ' ').replace('Z', '').slice(0, 23);
}
