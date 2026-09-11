export interface ColumnMigration {
  table: string;
  column: string;
  definition: string;
}

export const columnMigrations: readonly ColumnMigration[] = [
  { table: 'uploads', column: 'updated_at',
    definition: 'DATETIME(3) NOT NULL DEFAULT CURRENT_TIMESTAMP(3)' },
  { table: 'uploads', column: 'reviewer_user_id',
    definition: "VARCHAR(64) NOT NULL DEFAULT ''" },
  { table: 'uploads', column: 'review_detail', definition: 'TEXT NOT NULL' },
  { table: 'uploads', column: 'published_media_id',
    definition: "VARCHAR(128) NOT NULL DEFAULT ''" },
  { table: 'uploads', column: 'current_operation_id', definition: 'VARCHAR(128) NULL' },
  { table: 'tags', column: 'normalized_title',
    definition: "VARCHAR(128) NOT NULL DEFAULT ''" },
  { table: 'tags', column: 'status',
    definition: "ENUM('active', 'disabled', 'merged') NOT NULL DEFAULT 'active'" },
  { table: 'tags', column: 'created_by_account_id',
    definition: "VARCHAR(64) NOT NULL DEFAULT ''" },
  { table: 'tags', column: 'merged_into_tag_key',
    definition: "VARCHAR(96) NOT NULL DEFAULT ''" },
  { table: 'tags', column: 'active_normalized_title',
    definition: `VARCHAR(128) GENERATED ALWAYS AS
      (CASE WHEN status = 'active' THEN normalized_title ELSE NULL END) STORED` },
  { table: 'song_tags', column: 'prominence',
    definition: "ENUM('primary', 'secondary') NULL" },
  { table: 'song_tags', column: 'source',
    definition: "ENUM('moderation', 'administrator', 'migration') NOT NULL DEFAULT 'migration'" },
  { table: 'song_tags', column: 'updated_at', definition: 'DATETIME(3) NULL' }
];

export const activeTagUniqueIndexStatement =
  'CREATE UNIQUE INDEX uq_tags_active_normalized ON tags (active_normalized_title)';

export function columnMigrationStatement({ table, column, definition }: ColumnMigration): string {
  const identifier = /^[A-Za-z0-9_]+$/;
  if (!identifier.test(table) || !identifier.test(column)) {
    throw new Error(`Invalid MySQL migration identifier: ${table}.${column}`);
  }
  return `ALTER TABLE \`${table}\` ADD COLUMN \`${column}\` ${definition}`;
}

export const schemaStatements = [
  `CREATE TABLE IF NOT EXISTS users (
    user_id VARCHAR(64) PRIMARY KEY,
    username VARCHAR(128) NOT NULL UNIQUE,
    password_hash VARCHAR(255) NOT NULL,
    nickname VARCHAR(128) NOT NULL DEFAULT '',
    email VARCHAR(255) NOT NULL DEFAULT '',
    phone VARCHAR(64) NOT NULL DEFAULT '',
    created_at DATETIME(3) NOT NULL
  ) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci`,

  `CREATE TABLE IF NOT EXISTS account_profiles (
    user_id VARCHAR(64) PRIMARY KEY,
    display_name VARCHAR(128) NOT NULL DEFAULT '',
    disabled_at DATETIME(3) NULL,
    INDEX idx_account_profiles_disabled (disabled_at)
  ) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci`,

  `CREATE TABLE IF NOT EXISTS account_roles (
    user_id VARCHAR(64) PRIMARY KEY,
    role ENUM('user', 'admin', 'owner') NOT NULL DEFAULT 'user',
    owner_slot TINYINT GENERATED ALWAYS AS (IF(role = 'owner', 1, NULL)) STORED,
    UNIQUE KEY uq_single_owner (owner_slot),
    INDEX idx_account_roles_role (role)
  ) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci`,

  `CREATE TABLE IF NOT EXISTS server_bootstrap (
    singleton_id TINYINT PRIMARY KEY,
    initialized TINYINT(1) NOT NULL DEFAULT 0,
    code_digest VARCHAR(255) NULL,
    failed_attempts INT NOT NULL DEFAULT 0,
    blocked_until_ms BIGINT NOT NULL DEFAULT 0,
    created_at DATETIME(3) NOT NULL,
    consumed_at DATETIME(3) NULL
  ) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci`,

  `CREATE TABLE IF NOT EXISTS audit_events (
    audit_id BIGINT NOT NULL AUTO_INCREMENT PRIMARY KEY,
    event_type VARCHAR(96) NOT NULL,
    actor_user_id VARCHAR(64) NOT NULL DEFAULT '',
    details JSON NOT NULL,
    created_at_ms BIGINT NOT NULL,
    INDEX idx_audit_events_created (created_at_ms),
    INDEX idx_audit_events_type (event_type)
  ) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci`,

  `CREATE TABLE IF NOT EXISTS account_device_sessions (
    session_id VARCHAR(64) PRIMARY KEY,
    family_id VARCHAR(64) NOT NULL,
    user_id VARCHAR(64) NOT NULL,
    device_id VARCHAR(128) NOT NULL,
    access_digest CHAR(64) NOT NULL UNIQUE,
    access_expires_at_ms BIGINT NOT NULL,
    refresh_expires_at_ms BIGINT NOT NULL,
    revoked_at_ms BIGINT NULL,
    INDEX idx_account_sessions_family (family_id),
    INDEX idx_account_sessions_user (user_id),
    INDEX idx_account_sessions_device (device_id)
  ) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci`,

  `CREATE TABLE IF NOT EXISTS account_refresh_tokens (
    token_digest CHAR(64) PRIMARY KEY,
    session_id VARCHAR(64) NOT NULL,
    expires_at_ms BIGINT NOT NULL,
    consumed_at_ms BIGINT NULL,
    INDEX idx_account_refresh_session (session_id)
  ) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci`,

  `CREATE TABLE IF NOT EXISTS user_sync_revisions (
    user_id VARCHAR(64) PRIMARY KEY,
    current_revision BIGINT NOT NULL DEFAULT 0
  ) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci`,

  `CREATE TABLE IF NOT EXISTS user_sync_favorites (
    user_id VARCHAR(64) NOT NULL,
    entity_id VARCHAR(256) NOT NULL,
    liked TINYINT(1) NOT NULL,
    revision BIGINT NOT NULL,
    updated_at_ms BIGINT NOT NULL,
    tombstone_expires_at_ms BIGINT NULL,
    PRIMARY KEY (user_id, entity_id),
    INDEX idx_sync_favorite_tombstones (liked, tombstone_expires_at_ms)
  ) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci`,

  `CREATE TABLE IF NOT EXISTS user_sync_playlists (
    user_id VARCHAR(64) NOT NULL,
    playlist_id VARCHAR(256) NOT NULL,
    title VARCHAR(255) NOT NULL,
    cover_url VARCHAR(1024) NOT NULL DEFAULT '',
    description TEXT NOT NULL,
    deleted TINYINT(1) NOT NULL DEFAULT 0,
    revision BIGINT NOT NULL,
    PRIMARY KEY (user_id, playlist_id)
  ) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci`,

  `CREATE TABLE IF NOT EXISTS user_sync_playlist_items (
    user_id VARCHAR(64) NOT NULL,
    item_id VARCHAR(256) NOT NULL,
    playlist_id VARCHAR(256) NOT NULL,
    media_id VARCHAR(256) NOT NULL,
    position_value INT NOT NULL DEFAULT 0,
    deleted TINYINT(1) NOT NULL DEFAULT 0,
    revision BIGINT NOT NULL,
    PRIMARY KEY (user_id, item_id),
    INDEX idx_sync_playlist_items_order (user_id, playlist_id, position_value)
  ) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci`,

  `CREATE TABLE IF NOT EXISTS user_play_history (
    user_id VARCHAR(64) NOT NULL,
    history_id VARCHAR(256) NOT NULL,
    media_id VARCHAR(256) NOT NULL,
    played_at_ms BIGINT NOT NULL,
    position_ms BIGINT NOT NULL DEFAULT 0,
    revision BIGINT NOT NULL,
    PRIMARY KEY (user_id, history_id),
    INDEX idx_user_history_recent (user_id, played_at_ms)
  ) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci`,

  `CREATE TABLE IF NOT EXISTS inbox_user_states (
    user_id VARCHAR(64) NOT NULL,
    message_id VARCHAR(64) NOT NULL,
    read_at_ms BIGINT NULL,
    archived_at_ms BIGINT NULL,
    deleted_at_ms BIGINT NULL,
    revision BIGINT NOT NULL,
    PRIMARY KEY (user_id, message_id)
  ) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci`,

  `CREATE TABLE IF NOT EXISTS user_change_log (
    user_id VARCHAR(64) NOT NULL,
    revision BIGINT NOT NULL,
    mutation_id VARCHAR(128) NOT NULL,
    entity VARCHAR(32) NOT NULL,
    operation_name VARCHAR(32) NOT NULL,
    entity_id VARCHAR(256) NOT NULL,
    base_revision BIGINT NOT NULL DEFAULT 0,
    payload JSON NOT NULL,
    changed_at_ms BIGINT NOT NULL,
    PRIMARY KEY (user_id, revision),
    INDEX idx_user_change_mutation (user_id, mutation_id)
  ) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci`,

  `CREATE TABLE IF NOT EXISTS processed_mutations (
    user_id VARCHAR(64) NOT NULL,
    mutation_id VARCHAR(128) NOT NULL,
    revision BIGINT NOT NULL,
    created_at_ms BIGINT NOT NULL,
    PRIMARY KEY (user_id, mutation_id),
    INDEX idx_processed_mutations_created (created_at_ms)
  ) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci`,

  `CREATE TABLE IF NOT EXISTS user_tokens (
    token VARCHAR(128) PRIMARY KEY,
    user_id VARCHAR(64) NOT NULL,
    created_at DATETIME(3) NOT NULL,
    INDEX idx_user_tokens_user_id (user_id)
  ) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci`,

  `CREATE TABLE IF NOT EXISTS songs (
    music_id VARCHAR(64) PRIMARY KEY,
    title VARCHAR(255) NOT NULL,
    artist VARCHAR(255) NOT NULL DEFAULT '',
    album VARCHAR(255) NOT NULL DEFAULT '',
    duration INT NOT NULL DEFAULT 0,
    file_name VARCHAR(512) NOT NULL DEFAULT '',
    stream_url VARCHAR(1024) NOT NULL DEFAULT '',
    download_url VARCHAR(1024) NOT NULL DEFAULT '',
    cover_url VARCHAR(1024) NOT NULL DEFAULT '',
    lyric_url VARCHAR(1024) NOT NULL DEFAULT '',
    quality VARCHAR(64) NOT NULL DEFAULT '',
    created_at DATETIME(3) NOT NULL,
    INDEX idx_songs_title (title),
    INDEX idx_songs_artist (artist),
    INDEX idx_songs_created_at (created_at)
  ) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci`,

  `CREATE TABLE IF NOT EXISTS tags (
    tag_key VARCHAR(96) PRIMARY KEY,
    title VARCHAR(128) NOT NULL,
    normalized_title VARCHAR(128) NOT NULL,
    description TEXT NOT NULL,
    color VARCHAR(32) NOT NULL DEFAULT '',
    status ENUM('active', 'disabled', 'merged') NOT NULL DEFAULT 'active',
    created_by_account_id VARCHAR(64) NOT NULL DEFAULT '',
    merged_into_tag_key VARCHAR(96) NOT NULL DEFAULT '',
    active_normalized_title VARCHAR(128) GENERATED ALWAYS AS
      (CASE WHEN status = 'active' THEN normalized_title ELSE NULL END) STORED,
    created_at DATETIME(3) NOT NULL,
    updated_at DATETIME(3) NOT NULL,
    UNIQUE KEY uq_tags_active_normalized (active_normalized_title),
    INDEX idx_tags_title (title)
  ) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci`,

  `CREATE TABLE IF NOT EXISTS song_tags (
    music_id VARCHAR(64) NOT NULL,
    tag_key VARCHAR(96) NOT NULL,
    prominence ENUM('primary', 'secondary') NULL,
    weight INT NOT NULL DEFAULT 0,
    source ENUM('moderation', 'administrator', 'migration') NOT NULL DEFAULT 'migration',
    created_at DATETIME(3) NOT NULL,
    updated_at DATETIME(3) NULL,
    PRIMARY KEY (music_id, tag_key),
    INDEX idx_song_tags_tag_key (tag_key),
    INDEX idx_song_tags_music_id (music_id)
  ) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci`,

  `CREATE TABLE IF NOT EXISTS tag_aliases (
    alias_normalized VARCHAR(128) PRIMARY KEY,
    tag_key VARCHAR(96) NOT NULL,
    display_title VARCHAR(128) NOT NULL,
    created_by_account_id VARCHAR(64) NOT NULL DEFAULT '',
    created_at DATETIME(3) NOT NULL,
    INDEX idx_tag_aliases_tag_key (tag_key)
  ) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci`,

  `CREATE TABLE IF NOT EXISTS tag_proposals (
    proposal_id VARCHAR(64) PRIMARY KEY,
    operation_id VARCHAR(128) NOT NULL,
    proposer_account_id VARCHAR(64) NOT NULL,
    upload_id VARCHAR(64) NOT NULL DEFAULT '',
    music_id VARCHAR(64) NOT NULL DEFAULT '',
    entered_title VARCHAR(128) NOT NULL,
    normalized_title VARCHAR(128) NOT NULL,
    requested_prominence ENUM('primary', 'secondary') NOT NULL DEFAULT 'secondary',
    state ENUM('pending', 'accepted', 'merged', 'rejected', 'cancelled') NOT NULL DEFAULT 'pending',
    resolved_tag_key VARCHAR(96) NOT NULL DEFAULT '',
    reviewer_account_id VARCHAR(64) NOT NULL DEFAULT '',
    reason TEXT NOT NULL,
    created_at DATETIME(3) NOT NULL,
    updated_at DATETIME(3) NOT NULL,
    UNIQUE KEY uq_tag_proposal_operation (proposer_account_id, operation_id),
    INDEX idx_tag_proposals_review (state, created_at),
    INDEX idx_tag_proposals_upload (upload_id),
    INDEX idx_tag_proposals_music (music_id)
  ) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci`,

  `CREATE TABLE IF NOT EXISTS user_favorites (
    user_id VARCHAR(64) NOT NULL,
    music_id VARCHAR(64) NOT NULL,
    scope VARCHAR(32) NOT NULL DEFAULT 'music',
    title VARCHAR(255) NOT NULL,
    artist VARCHAR(255) NOT NULL DEFAULT '',
    album VARCHAR(255) NOT NULL DEFAULT '',
    duration INT NOT NULL DEFAULT 0,
    file_name VARCHAR(512) NOT NULL DEFAULT '',
    stream_url VARCHAR(1024) NOT NULL DEFAULT '',
    download_url VARCHAR(1024) NOT NULL DEFAULT '',
    cover_url VARCHAR(1024) NOT NULL DEFAULT '',
    lyric_url VARCHAR(1024) NOT NULL DEFAULT '',
    quality VARCHAR(64) NOT NULL DEFAULT '',
    music_url VARCHAR(1024) NOT NULL DEFAULT '',
    created_at DATETIME(3) NOT NULL,
    PRIMARY KEY (user_id, music_id, scope),
    INDEX idx_user_favorites_user_id (user_id),
    INDEX idx_user_favorites_music_id (music_id)
  ) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci`,

  `CREATE TABLE IF NOT EXISTS playlists (
    playlist_id VARCHAR(64) PRIMARY KEY,
    user_id VARCHAR(64) NOT NULL DEFAULT '',
    title VARCHAR(255) NOT NULL,
    cover_url VARCHAR(1024) NOT NULL DEFAULT '',
    description TEXT NOT NULL,
    is_public TINYINT(1) NOT NULL DEFAULT 0,
    sort_order INT NOT NULL DEFAULT 0,
    created_at DATETIME(3) NOT NULL,
    updated_at DATETIME(3) NOT NULL,
    INDEX idx_playlists_user_id (user_id),
    INDEX idx_playlists_public (is_public, sort_order)
  ) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci`,

  `CREATE TABLE IF NOT EXISTS playlist_songs (
    playlist_id VARCHAR(64) NOT NULL,
    music_id VARCHAR(64) NOT NULL,
    position INT NOT NULL DEFAULT 0,
    created_at DATETIME(3) NOT NULL,
    PRIMARY KEY (playlist_id, music_id),
    INDEX idx_playlist_songs_playlist (playlist_id, position),
    INDEX idx_playlist_songs_music (music_id)
  ) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci`,

  `CREATE TABLE IF NOT EXISTS inbox_messages (
    message_id VARCHAR(64) PRIMARY KEY,
    sender VARCHAR(128) NOT NULL DEFAULT '',
    subject VARCHAR(255) NOT NULL,
    body TEXT NOT NULL,
    category VARCHAR(64) NOT NULL DEFAULT '',
    recipient_scope ENUM('broadcast', 'private') NOT NULL DEFAULT 'broadcast',
    recipient_user_id VARCHAR(64) NOT NULL DEFAULT '',
    payload JSON NULL,
    expire_at DATETIME(3) NULL,
    created_at DATETIME(3) NOT NULL,
    INDEX idx_inbox_recipient (recipient_scope, recipient_user_id),
    INDEX idx_inbox_created_at (created_at)
  ) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci`,

  `CREATE TABLE IF NOT EXISTS uploads (
    upload_id VARCHAR(64) PRIMARY KEY,
    user_id VARCHAR(64) NOT NULL DEFAULT '',
    username VARCHAR(128) NOT NULL DEFAULT '',
    original_name VARCHAR(512) NOT NULL,
    stored_name VARCHAR(512) NOT NULL,
    size BIGINT NOT NULL DEFAULT 0,
    status VARCHAR(64) NOT NULL DEFAULT '',
    created_at DATETIME(3) NOT NULL,
    updated_at DATETIME(3) NOT NULL,
    reviewer_user_id VARCHAR(64) NOT NULL DEFAULT '',
    review_detail TEXT NOT NULL,
    published_media_id VARCHAR(128) NOT NULL DEFAULT '',
    current_operation_id VARCHAR(128) NULL,
    INDEX idx_uploads_user_id (user_id),
    INDEX idx_uploads_created_at (created_at),
    INDEX idx_uploads_review_queue (status, created_at),
    INDEX idx_uploads_operation (current_operation_id)
  ) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci`,

  `CREATE TABLE IF NOT EXISTS upload_operations (
    operation_id VARCHAR(128) NOT NULL,
    upload_id VARCHAR(64) NOT NULL,
    state VARCHAR(64) NOT NULL,
    detail TEXT NOT NULL,
    completed_at DATETIME(3) NOT NULL,
    UNIQUE KEY uq_upload_operation (operation_id),
    INDEX idx_upload_operations_upload (upload_id, completed_at)
  ) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci`,

  `CREATE TABLE IF NOT EXISTS themes (
    theme_key VARCHAR(96) PRIMARY KEY,
    title VARCHAR(128) NOT NULL,
    keyword VARCHAR(128) NOT NULL DEFAULT '',
    cover_url VARCHAR(1024) NOT NULL DEFAULT '',
    description TEXT NOT NULL,
    sort_order INT NOT NULL DEFAULT 0,
    enabled TINYINT(1) NOT NULL DEFAULT 1,
    created_at DATETIME(3) NOT NULL
  ) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci`,

  `CREATE TABLE IF NOT EXISTS music_themes (
    music_id VARCHAR(64) NOT NULL,
    theme_key VARCHAR(96) NOT NULL,
    weight INT NOT NULL DEFAULT 0,
    created_at DATETIME(3) NOT NULL,
    PRIMARY KEY (music_id, theme_key),
    INDEX idx_music_themes_theme_key (theme_key),
    INDEX idx_music_themes_music_id (music_id)
  ) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci`
];
