import { changedRows, insertBatch } from './mysqlBatch.js';
import mysql, { type Pool, type PoolConnection, type RowDataPacket } from 'mysql2/promise';
import type { MySqlConfig } from '../../core/config.js';
import type { Store, StoreScope } from '../store.js';
import type {
  DatabaseShape,
  FavoriteRecord,
  InboxMessage,
  MusicRecord,
  MusicTagRecord,
  MusicThemeRecord,
  PlaylistRecord,
  PlaylistSongRecord,
  TagAliasRecord,
  TagProposalRecord,
  TagRecord,
  ThemeRecord,
  Token,
  UploadOperationRecord,
  UploadRecord,
  User
} from '../types.js';
import {
  columnMigrations,
  columnMigrationStatement,
  schemaStatements,
  type ColumnMigration
} from './schema.js';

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
  tagAliases: [],
  tagProposals: [],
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
    for (const migration of columnMigrations) {
      await this.ensureColumn(migration);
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

  async read(scope?: StoreScope): Promise<DatabaseShape> {
    const pool = this.requirePool();
    // Repair runs once during initialization. A scoped read never touches unrelated data.
    const include = (group: StoreScope | undefined, sql: string) =>
      !scope || scope === group ? pool.query<AnyRow[]>(sql) : Promise.resolve([[] as AnyRow[]] as const);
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
      tagAliases,
      tagProposals,
      playlists,
      playlistSongs
    ] = await Promise.all([
      include(undefined, 'SELECT * FROM users'),
      include(undefined, 'SELECT * FROM user_tokens'),
      include(undefined, 'SELECT * FROM songs'),
      include('favorites', 'SELECT * FROM user_favorites'),
      include('inbox', 'SELECT * FROM inbox_messages'),
      include(undefined, 'SELECT * FROM uploads'),
      include(undefined, 'SELECT * FROM upload_operations'),
      include('themes', 'SELECT * FROM themes'),
      include('themes', 'SELECT * FROM music_themes'),
      include(undefined, 'SELECT * FROM tags'),
      include(undefined, 'SELECT * FROM song_tags'),
      include(undefined, 'SELECT * FROM tag_aliases'),
      include(undefined, 'SELECT * FROM tag_proposals'),
      include('playlists', 'SELECT * FROM playlists'),
      include('playlists', 'SELECT * FROM playlist_songs')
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
      tagAliases: tagAliases[0].map((row) => this.mapTagAlias(row)),
      tagProposals: tagProposals[0].map((row) => this.mapTagProposal(row)),
      playlists: playlists[0].map((row) => this.mapPlaylist(row)),
      playlistSongs: playlistSongs[0].map((row) => this.mapPlaylistSong(row))
    });
  }

  async write(data: DatabaseShape): Promise<void> {
    return this.persist(data);
  }

  private async persist(data: DatabaseShape, before?: DatabaseShape): Promise<void> {
    const pool = this.requirePool();
    const clean = this.cleanShape(data);
    const connection = await pool.getConnection();
    try {
      await connection.beginTransaction();
      if (!before) await this.clear(connection);
      else {
        clean.users = await changedRows(connection, 'users', ['userId'], before.users, clean.users);
        clean.tokens = await changedRows(connection, 'user_tokens', ['token'], before.tokens, clean.tokens);
        clean.music = await changedRows(connection, 'songs', ['musicId'], before.music, clean.music);
        clean.favorites = await changedRows(
          connection,
          'user_favorites',
          ['userId', 'musicId', 'scope'],
          before.favorites,
          clean.favorites
        );
        clean.inbox = await changedRows(
          connection,
          'inbox_messages',
          ['messageId'],
          before.inbox,
          clean.inbox
        );
        clean.uploads = await changedRows(connection, 'uploads', ['uploadId'], before.uploads, clean.uploads);
        clean.uploadOperations = await changedRows(
          connection,
          'upload_operations',
          ['operationId'],
          before.uploadOperations ?? [],
          clean.uploadOperations ?? []
        );
        clean.themes = await changedRows(connection, 'themes', ['themeKey'], before.themes, clean.themes);
        clean.musicThemes = await changedRows(
          connection,
          'music_themes',
          ['musicId', 'themeKey'],
          before.musicThemes,
          clean.musicThemes
        );
        clean.tags = await changedRows(connection, 'tags', ['tagKey'], before.tags, clean.tags);
        clean.musicTags = await changedRows(
          connection,
          'song_tags',
          ['musicId', 'tagKey'],
          before.musicTags,
          clean.musicTags
        );
        clean.tagAliases = await changedRows(
          connection,
          'tag_aliases',
          ['aliasNormalized'],
          before.tagAliases,
          clean.tagAliases
        );
        clean.tagProposals = await changedRows(
          connection,
          'tag_proposals',
          ['proposalId'],
          before.tagProposals,
          clean.tagProposals
        );
        clean.playlists = await changedRows(
          connection,
          'playlists',
          ['playlistId'],
          before.playlists,
          clean.playlists
        );
        clean.playlistSongs = await changedRows(
          connection,
          'playlist_songs',
          ['playlistId', 'musicId'],
          before.playlistSongs,
          clean.playlistSongs
        );
      }
      await this.insertUsers(connection, clean.users);
      await this.insertTokens(connection, clean.tokens);
      await this.insertMusic(connection, clean.music);
      await this.insertTags(connection, clean.tags);
      await this.insertTagAliases(connection, clean.tagAliases);
      await this.insertTagProposals(connection, clean.tagProposals);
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

  async update<T>(mutator: (data: DatabaseShape) => T | Promise<T>, scope?: StoreScope): Promise<T> {
    const next = this.writeQueue.then(async () => {
      const data = await this.read(scope);
      const before = structuredClone(data);
      const result = await mutator(data);
      await this.persist(data, before);
      return result;
    });
    this.writeQueue = next.then(
      () => undefined,
      () => undefined
    );
    return next;
  }

  async users() {
    return (await this.read()).users;
  }
  async tokens() {
    return (await this.read()).tokens;
  }
  async music() {
    return (await this.read()).music;
  }
  async favorites() {
    return (await this.read('favorites')).favorites;
  }
  async inbox() {
    return (await this.read('inbox')).inbox;
  }
  async uploads() {
    return (await this.read()).uploads;
  }
  async themes() {
    return (await this.read('themes')).themes;
  }
  async musicThemes() {
    return (await this.read('themes')).musicThemes;
  }
  async tags() {
    return (await this.read()).tags;
  }
  async musicTags() {
    return (await this.read()).musicTags;
  }
  async playlists() {
    return (await this.read('playlists')).playlists;
  }
  async playlistSongs() {
    return (await this.read('playlists')).playlistSongs;
  }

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

  private async ensureColumn({ table, column, definition }: ColumnMigration): Promise<void> {
    const pool = this.requirePool();
    const [rows] = await pool.execute<RowDataPacket[]>(
      `SELECT 1 FROM information_schema.COLUMNS
       WHERE TABLE_SCHEMA = ? AND TABLE_NAME = ? AND COLUMN_NAME = ? LIMIT 1`,
      [this.config.database, table, column]
    );
    if (rows.length > 0) return;

    try {
      await pool.execute(columnMigrationStatement({ table, column, definition }));
    } catch (error) {
      // Another server instance may have completed the same idempotent migration first.
      if ((error as { code?: unknown })?.code !== 'ER_DUP_FIELDNAME') throw error;
    }
  }

  private async repairDanglingLinks(): Promise<void> {
    const pool = this.requirePool();
    await pool.execute(
      `DELETE st FROM song_tags st
       LEFT JOIN tags t ON t.tag_key = st.tag_key
       WHERE t.tag_key IS NULL`
    );
    await pool.execute(
      `DELETE ta FROM tag_aliases ta
       LEFT JOIN tags t ON t.tag_key = ta.tag_key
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
        normalizedTitle: tag.normalizedTitle ?? normalizeStoredTagTitle(tag.title),
        description: tag.description ?? '',
        color: tag.color ?? '',
        status: tag.status ?? 'active',
        createdByAccountId: tag.createdByAccountId ?? '',
        mergedIntoTagKey: tag.mergedIntoTagKey ?? '',
        updatedAt: tag.updatedAt || tag.createdAt
      })),
      musicTags: (data.musicTags ?? [])
        .filter((link) => tagKeys.has(link.tagKey))
        .map((link) => ({
          ...link,
          source: link.source ?? 'migration',
          updatedAt: link.updatedAt || link.createdAt
        })),
      tagAliases: (data.tagAliases ?? []).filter((alias) => tagKeys.has(alias.tagKey)),
      tagProposals: data.tagProposals ?? [],
      musicThemes: (data.musicThemes ?? []).filter((link) => themeKeys.has(link.themeKey)),
      playlistSongs: (data.playlistSongs ?? []).filter((link) => playlistIds.has(link.playlistId))
    };
  }

  private async clear(connection: PoolConnection): Promise<void> {
    for (const table of [
      'song_tags',
      'tag_proposals',
      'tag_aliases',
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
    await insertBatch(
      connection,
      `INSERT INTO users (user_id, username, password_hash, nickname, email, phone, created_at)`,
      rows,
      (row) => [
        row.userId,
        row.username,
        row.passwordHash,
        row.nickname,
        row.email,
        row.phone,
        mysqlDate(row.createdAt)
      ]
    );
  }

  private async insertTokens(connection: PoolConnection, rows: Token[]): Promise<void> {
    await insertBatch(connection, 'INSERT INTO user_tokens (token, user_id, created_at)', rows, (row) => [
      row.token,
      row.userId,
      mysqlDate(row.createdAt)
    ]);
  }

  private async insertMusic(connection: PoolConnection, rows: MusicRecord[]): Promise<void> {
    await insertBatch(
      connection,
      `INSERT INTO songs
         (music_id, title, artist, album, duration, file_name, stream_url, download_url, cover_url, lyric_url, quality, created_at)`,
      rows,
      (row) => [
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

  private async insertTags(connection: PoolConnection, rows: TagRecord[]): Promise<void> {
    await insertBatch(
      connection,
      `INSERT INTO tags
         (tag_key, title, normalized_title, description, color, status,
          created_by_account_id, merged_into_tag_key, created_at, updated_at)`,
      rows,
      (row) => [
        row.tagKey,
        row.title,
        row.normalizedTitle ?? normalizeStoredTagTitle(row.title),
        row.description,
        row.color,
        row.status ?? 'active',
        row.createdByAccountId ?? '',
        row.mergedIntoTagKey ?? '',
        mysqlDate(row.createdAt),
        mysqlDate(row.updatedAt)
      ]
    );
  }

  private async insertTagAliases(connection: PoolConnection, rows: TagAliasRecord[]): Promise<void> {
    await insertBatch(
      connection,
      `INSERT INTO tag_aliases
         (alias_normalized, tag_key, display_title, created_by_account_id, created_at)`,
      rows,
      (row) => [
        row.aliasNormalized,
        row.tagKey,
        row.displayTitle,
        row.createdByAccountId,
        mysqlDate(row.createdAt)
      ]
    );
  }

  private async insertTagProposals(connection: PoolConnection, rows: TagProposalRecord[]): Promise<void> {
    await insertBatch(
      connection,
      `INSERT INTO tag_proposals
         (proposal_id, operation_id, proposer_account_id, upload_id, music_id,
          entered_title, normalized_title, requested_prominence, state,
          resolved_tag_key, reviewer_account_id, reason, created_at, updated_at)`,
      rows,
      (row) => [
        row.proposalId,
        row.operationId,
        row.proposerAccountId,
        row.uploadId,
        row.musicId,
        row.enteredTitle,
        row.normalizedTitle,
        row.requestedProminence,
        row.state,
        row.resolvedTagKey,
        row.reviewerAccountId,
        row.reason,
        mysqlDate(row.createdAt),
        mysqlDate(row.updatedAt)
      ]
    );
  }

  private async insertMusicTags(connection: PoolConnection, rows: MusicTagRecord[]): Promise<void> {
    await insertBatch(
      connection,
      `INSERT INTO song_tags
         (music_id, tag_key, prominence, weight, source, created_at, updated_at)`,
      rows,
      (row) => [
        row.musicId,
        row.tagKey,
        row.prominence ?? null,
        row.weight,
        row.source ?? 'migration',
        mysqlDate(row.createdAt),
        mysqlDate(row.updatedAt || row.createdAt)
      ]
    );
  }

  private async insertFavorites(connection: PoolConnection, rows: FavoriteRecord[]): Promise<void> {
    await insertBatch(
      connection,
      `INSERT INTO user_favorites
         (user_id, music_id, scope, title, artist, album, duration, file_name, stream_url, download_url, cover_url, lyric_url, quality, music_url, created_at)`,
      rows,
      (row) => [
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

  private async insertPlaylists(connection: PoolConnection, rows: PlaylistRecord[]): Promise<void> {
    await insertBatch(
      connection,
      `INSERT INTO playlists
         (playlist_id, user_id, title, cover_url, description, is_public, sort_order, created_at, updated_at)`,
      rows,
      (row) => [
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

  private async insertPlaylistSongs(connection: PoolConnection, rows: PlaylistSongRecord[]): Promise<void> {
    await insertBatch(
      connection,
      'INSERT INTO playlist_songs (playlist_id, music_id, position, created_at)',
      rows,
      (row) => [row.playlistId, row.musicId, row.position, mysqlDate(row.createdAt)]
    );
  }

  private async insertInbox(connection: PoolConnection, rows: InboxMessage[]): Promise<void> {
    await insertBatch(
      connection,
      `INSERT INTO inbox_messages
         (message_id, sender, subject, body, category, recipient_scope, recipient_user_id, payload, expire_at, created_at)`,
      rows,
      (row) => [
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

  private async insertUploads(connection: PoolConnection, rows: UploadRecord[]): Promise<void> {
    await insertBatch(
      connection,
      `INSERT INTO uploads
         (upload_id, user_id, username, original_name, stored_name, size, status,
          created_at, updated_at, reviewer_user_id, review_detail,
          published_media_id, current_operation_id)`,
      rows,
      (row) => [
        row.uploadId,
        row.userId,
        row.username,
        row.originalName,
        row.storedName,
        row.size,
        row.status,
        mysqlDate(row.createdAt),
        mysqlDate(row.updatedAt || row.createdAt),
        row.reviewerUserId ?? '',
        row.reviewDetail ?? '',
        row.publishedMediaId ?? '',
        row.currentOperationId || null
      ]
    );
  }

  private async insertUploadOperations(
    connection: PoolConnection,
    rows: UploadOperationRecord[]
  ): Promise<void> {
    await insertBatch(
      connection,
      `INSERT INTO upload_operations
         (operation_id, upload_id, state, detail, completed_at)`,
      rows,
      (row) => [row.operationId, row.uploadId, row.state, row.detail, mysqlDate(row.completedAt)]
    );
  }

  private async insertThemes(connection: PoolConnection, rows: ThemeRecord[]): Promise<void> {
    await insertBatch(
      connection,
      `INSERT INTO themes (theme_key, title, keyword, cover_url, description, sort_order, enabled, created_at)`,
      rows,
      (row) => [
        row.themeKey,
        row.title,
        row.keyword,
        row.coverUrl,
        row.description,
        row.sortOrder,
        row.enabled ? 1 : 0,
        mysqlDate(row.createdAt)
      ]
    );
  }

  private async insertMusicThemes(connection: PoolConnection, rows: MusicThemeRecord[]): Promise<void> {
    await insertBatch(
      connection,
      'INSERT INTO music_themes (music_id, theme_key, weight, created_at)',
      rows,
      (row) => [row.musicId, row.themeKey, row.weight, mysqlDate(row.createdAt)]
    );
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
      currentOperationId: row.current_operation_id ? String(row.current_operation_id) : undefined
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
      normalizedTitle: String(row.normalized_title ?? ''),
      description: String(row.description ?? ''),
      color: String(row.color ?? ''),
      status: tagStatus(row.status),
      createdByAccountId: String(row.created_by_account_id ?? ''),
      mergedIntoTagKey: String(row.merged_into_tag_key ?? ''),
      createdAt: String(row.created_at),
      updatedAt: String(row.updated_at ?? row.created_at)
    };
  }

  private mapMusicTag(row: AnyRow): MusicTagRecord {
    return {
      musicId: String(row.music_id),
      tagKey: String(row.tag_key),
      prominence: tagProminence(row.prominence),
      weight: Number(row.weight ?? 0),
      source: tagAssignmentSource(row.source),
      createdAt: String(row.created_at),
      updatedAt: String(row.updated_at ?? row.created_at)
    };
  }

  private mapTagAlias(row: AnyRow): TagAliasRecord {
    return {
      aliasNormalized: String(row.alias_normalized),
      tagKey: String(row.tag_key),
      displayTitle: String(row.display_title),
      createdByAccountId: String(row.created_by_account_id ?? ''),
      createdAt: String(row.created_at)
    };
  }

  private mapTagProposal(row: AnyRow): TagProposalRecord {
    return {
      proposalId: String(row.proposal_id),
      operationId: String(row.operation_id),
      proposerAccountId: String(row.proposer_account_id),
      uploadId: String(row.upload_id ?? ''),
      musicId: String(row.music_id ?? ''),
      enteredTitle: String(row.entered_title),
      normalizedTitle: String(row.normalized_title),
      requestedProminence: row.requested_prominence === 'primary' ? 'primary' : 'secondary',
      state: tagProposalState(row.state),
      resolvedTagKey: String(row.resolved_tag_key ?? ''),
      reviewerAccountId: String(row.reviewer_account_id ?? ''),
      reason: String(row.reason ?? ''),
      createdAt: String(row.created_at),
      updatedAt: String(row.updated_at ?? row.created_at)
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

function normalizeStoredTagTitle(value: string): string {
  return value.normalize('NFKC').trim().replace(/\s+/gu, ' ').toLowerCase();
}

function tagStatus(value: unknown): TagRecord['status'] {
  return value === 'disabled' || value === 'merged' ? value : 'active';
}

function tagProminence(value: unknown): MusicTagRecord['prominence'] {
  if (value === 'primary' || value === 'secondary') return value;
  return undefined;
}

function tagAssignmentSource(value: unknown): MusicTagRecord['source'] {
  if (value === 'moderation' || value === 'administrator') return value;
  return 'migration';
}

function tagProposalState(value: unknown): TagProposalRecord['state'] {
  if (value === 'accepted' || value === 'merged' || value === 'rejected' || value === 'cancelled') {
    return value;
  }
  return 'pending';
}
