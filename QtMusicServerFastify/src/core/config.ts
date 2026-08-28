import { resolve } from 'node:path';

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
  uploadDir: string;
  coverDir: string;
  lyricDir: string;
  catalogDatabasePath: string;
  catalogRescanSeconds: number;
  publicBaseUrl: string;
  mysql: MySqlConfig;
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
    uploadDir: resolve(dataDir, 'uploads'),
    coverDir: resolve(dataDir, 'covers'),
    lyricDir: resolve(dataDir, 'lyrics'),
    catalogDatabasePath: resolve(env('QTMUSIC_CATALOG_DB', resolve(dataDir, 'catalog.db'))),
    catalogRescanSeconds: Math.max(1, numberEnv('QTMUSIC_CATALOG_RESCAN_SECONDS', 30)),
    publicBaseUrl: env('QTMUSIC_PUBLIC_BASE_URL', `http://${host}:${port}`),
    mysql: {
      host: env('QTMUSIC_MYSQL_HOST', '127.0.0.1'),
      port: numberEnv('QTMUSIC_MYSQL_PORT', 3306),
      user: env('QTMUSIC_MYSQL_USER', 'qtmusic'),
      password: env('QTMUSIC_MYSQL_PASSWORD', 'qtmusic'),
      database: env('QTMUSIC_MYSQL_DATABASE', 'qtmusic'),
      connectionLimit: numberEnv('QTMUSIC_MYSQL_CONNECTION_LIMIT', 10),
      repairDanglingLinks: boolEnv('QTMUSIC_MYSQL_REPAIR_DANGLING_LINKS', true)
    }
  };
}
