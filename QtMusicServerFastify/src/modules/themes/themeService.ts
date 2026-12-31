import type { Store } from '../../storage/store.js';
import type { MediaCatalog } from '../../catalog/mediaCatalog.js';
import type { CatalogTrack } from '../../catalog/catalogTypes.js';
import type { ThemeRecord } from '../../storage/types.js';
import { nowIso } from '../../core/time.js';

export class ThemeService {
  constructor(private readonly store: Store, private readonly catalog: MediaCatalog) {}

  async seed(): Promise<void> {
    await this.store.update((data) => {
      if (data.themes.length > 0) return;
      data.themes.push(
        this.theme('chinese_pop', '华语流行', '华语流行', 10),
        this.theme('new_songs', '新歌', '新歌', 20),
        this.theme('study', '学习', '学习', 30),
        this.theme('piano', '钢琴', '钢琴', 40)
      );
    }, 'themes');
  }

  async list(): Promise<ThemeRecord[]> {
    await this.seed();
    return (await this.store.themes())
      .filter((theme) => theme.enabled)
      .sort((a, b) => a.sortOrder - b.sortOrder);
  }

  async music(themeKey: string, limit: number, offset: number): Promise<CatalogTrack[]> {
    const data = await this.store.read('themes');
    const ids = data.musicThemes
      .filter((link) => link.themeKey === themeKey)
      .sort((a, b) => b.weight - a.weight)
      .map((link) => link.musicId);
    return this.catalog.findMany(ids.slice(offset, offset + limit));
  }

  private theme(themeKey: string, title: string, keyword: string, sortOrder: number): ThemeRecord {
    return {
      themeKey,
      title,
      keyword,
      coverUrl: '',
      description: '',
      sortOrder,
      enabled: true,
      createdAt: nowIso()
    };
  }
}
