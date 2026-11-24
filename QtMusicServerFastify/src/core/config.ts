import { resolve } from 'node:path';
import type { ServerIdentityConfig } from '../security/securityTypes.js';

export type StorageDriver = 'mysql' | 'json';

export interface MySqlConfig {
  host: string;
  port: number;
  user: string;
  password: string;
  database: string;
  connectionLimit: number;
  repairDanglingLinks: boolean;
}

export interface AppConfig {
  host: string;
  port: number;
  storageDriver: StorageDriver;
  dataDir: string;
  musicDir: string;
  mvDirectory: string;
  uploadDir: string;
  coverDir: string;
  lyricDir: string;
  catalogDatabasePath: string;
  catalogRescanSeconds: number;
  securityDatabasePath: string;
  protocolVersion: number;
  adminPort: number;
  mdnsEnabled: boolean;
  publicBaseUrl: string;
  serverIdentity: ServerIdentityConfig;
  mysql: MySqlConfig;
  bootstrap: {
    maxAttempts: number;
    blockMs: number;
  };
  uploads: {
    maxFileBytes: number;
    maxAcceptedPerDay: number;
    allowedExtensions: string[];
  };
  representations: {
    enabled: boolean;
    databasePath: string;
    cacheDir: string;
    ffmpegPath: string;
    ffprobePath: string;
    maxBytes: number;
    minFreeBytes: number;
    workers: number;
    maxAttempts: number;
    cleanupIntervalSeconds: number;
  };
}

function env(name: string, fallback: string): string {
  return process.env[name]?.trim() || fallback;
}

function numberEnv(name: string, fallback: number): number {
  const value = Number(env(name, String(fallback)));
  return Number.isFinite(value) ? value : fallback;
}

function boolEnv(name: string, fallback: boolean): boolean {
  const value = process.env[name]?.trim().toLowerCase();
  if (!value) return fallback;
  return ['1', 'true', 'yes', 'on'].includes(value);
}

export function loadConfig(): AppConfig {
  const dataDir = resolve(env('QTMUSIC_DATA_DIR', 'data'));
  const host = env('QTMUSIC_SERVER_HOST', '127.0.0.1');
  const port = numberEnv('QTMUSIC_SERVER_PORT', 9001);
  const storageDriver = env('QTMUSIC_STORAGE_DRIVER', 'mysql') === 'json' ? 'json' : 'mysql';
  return {
    host,
    port,
    storageDriver,
    dataDir,
    musicDir: resolve(dataDir, 'music'),
    mvDirectory: resolve(env('QTMUSIC_MV_DIR', resolve(dataDir, 'music', 'MV_Video'))),
    uploadDir: resolve(dataDir, 'uploads'),
    coverDir: resolve(dataDir, 'covers'),
    lyricDir: resolve(dataDir, 'lyrics'),
    catalogDatabasePath: resolve(env('QTMUSIC_CATALOG_DB', resolve(dataDir, 'catalog.db'))),
    catalogRescanSeconds: Math.max(1, numberEnv('QTMUSIC_CATALOG_RESCAN_SECONDS', 30)),
    securityDatabasePath: resolve(env(
      'QTMUSIC_SECURITY_DB',
      resolve(dataDir, 'devices.db')
    )),
    protocolVersion: Math.max(1, numberEnv('QTMUSIC_PROTOCOL_VERSION', 1)),
    adminPort: Math.max(1, numberEnv('QTMUSIC_ADMIN_PORT', 9002)),
    mdnsEnabled: boolEnv('QTMUSIC_MDNS_ENABLED', true),
    publicBaseUrl: env('QTMUSIC_PUBLIC_BASE_URL', `https://${host}:${port}`),
    serverIdentity: {
      serverIdPath: resolve(env('QTMUSIC_SERVER_ID_PATH', resolve(dataDir, 'server-id'))),
      certificatePath: resolve(env(
        'QTMUSIC_TLS_CERT_PATH',
        resolve(dataDir, 'tls', 'server-cert.pem')
      )),
      privateKeyPath: resolve(env(
        'QTMUSIC_TLS_KEY_PATH',
        resolve(dataDir, 'tls', 'server-key.pem')
      )),
      displayName: env('QTMUSIC_SERVER_NAME', 'QtMusic Library')
    },
    mysql: {
      host: env('QTMUSIC_MYSQL_HOST', '127.0.0.1'),
      port: numberEnv('QTMUSIC_MYSQL_PORT', 3306),
      user: env('QTMUSIC_MYSQL_USER', 'qtmusic'),
      password: env('QTMUSIC_MYSQL_PASSWORD', 'qtmusic'),
      database: env('QTMUSIC_MYSQL_DATABASE', 'qtmusic'),
      connectionLimit: numberEnv('QTMUSIC_MYSQL_CONNECTION_LIMIT', 10),
      repairDanglingLinks: boolEnv('QTMUSIC_MYSQL_REPAIR_DANGLING_LINKS', true)
    },
    bootstrap: {
      maxAttempts: Math.max(1, numberEnv('QTMUSIC_BOOTSTRAP_MAX_ATTEMPTS', 5)),
      blockMs: Math.max(1_000, numberEnv('QTMUSIC_BOOTSTRAP_BLOCK_SECONDS', 60) * 1_000)
    },
    uploads: {
      maxFileBytes: Math.max(1, numberEnv('QTMUSIC_UPLOAD_MAX_BYTES', 200 * 1024 ** 2)),
      maxAcceptedPerDay: Math.max(1, numberEnv('QTMUSIC_UPLOADS_PER_DAY', 5)),
      allowedExtensions: env(
        'QTMUSIC_UPLOAD_EXTENSIONS',
        '.mp3,.flac,.wav,.m4a,.ogg,.aac,.wma'
      ).split(',').map((item) => item.trim().toLocaleLowerCase('en-US'))
        .filter((item) => item.startsWith('.') && item.length > 1)
    },
    representations: {
      enabled: boolEnv('QTMUSIC_TRANSCODING_ENABLED', true),
      databasePath: resolve(env('QTMUSIC_REPRESENTATIONS_DB', resolve(dataDir, 'representations.db'))),
      cacheDir: resolve(env('QTMUSIC_REPRESENTATIONS_DIR', resolve(dataDir, 'representations'))),
      ffmpegPath: env('QTMUSIC_FFMPEG_PATH', 'ffmpeg'),
      ffprobePath: env('QTMUSIC_FFPROBE_PATH', 'ffprobe'),
      maxBytes: Math.max(0, numberEnv('QTMUSIC_REPRESENTATIONS_MAX_BYTES', 20 * 1024 ** 3)),
      minFreeBytes: Math.max(0, numberEnv('QTMUSIC_REPRESENTATIONS_MIN_FREE_BYTES', 2 * 1024 ** 3)),
      workers: Math.max(1, numberEnv('QTMUSIC_TRANSCODING_WORKERS', 1)),
      maxAttempts: Math.max(1, numberEnv('QTMUSIC_TRANSCODING_MAX_ATTEMPTS', 2)),
      cleanupIntervalSeconds: Math.max(30, numberEnv(
        'QTMUSIC_REPRESENTATIONS_CLEANUP_SECONDS', 30 * 60))
    }
  };
}
