import type { MediaCatalog } from '../../catalog/mediaCatalog.js';
import type { CatalogTrack } from '../../catalog/catalogTypes.js';
import type { AppConfig } from '../../core/config.js';

export class MediaService {
  constructor(private readonly catalog: MediaCatalog, private readonly config: AppConfig) {}

  async list(limit: number, offset: number): Promise<CatalogTrack[]> {
    return (await this.catalog.snapshot(limit, offset)).tracks;
  }

  async search(term: string, limit: number, offset: number): Promise<CatalogTrack[]> {
    return (await this.catalog.search(term, limit, offset)).tracks;
  }

  payload(music: CatalogTrack): Record<string, unknown> {
    const streamPath = `/media/stream/${music.mediaId}`;
    const downloadPath = `/media/download/${music.mediaId}`;
    const absolute = (path: string) => `${this.config.publicBaseUrl}${path}`;
    return {
      music_id: music.mediaId,
      title: music.title,
      artist: music.artist,
      album: music.album,
      duration: music.durationMs,
      duration_ms: music.durationMs,
      stream_url: absolute(streamPath),
      music_url: absolute(streamPath),
      download_url: absolute(downloadPath),
      cover_url: '',
      lyric_url: '',
      quality: music.quality,
      file_size: music.fileSize,
      content_type: music.contentType,
      accepts_ranges: true,
      etag: `"${music.versionTag}"`,
      last_modified: music.lastModified,
      version_tag: music.versionTag,
      content_hash: music.contentHash
    };
  }
}
