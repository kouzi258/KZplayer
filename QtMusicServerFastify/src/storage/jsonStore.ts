import { mkdir, readFile, writeFile } from 'node:fs/promises';
import { dirname } from 'node:path';
import type { DatabaseShape } from './types.js';
import type { Store } from './store.js';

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

export class JsonFileStore implements Store {
  private writeQueue = Promise.resolve();

  constructor(private readonly filePath: string) {}

  async health(): Promise<boolean> {
    try {
      await this.read();
      return true;
    } catch {
      return false;
    }
  }

  async read(): Promise<DatabaseShape> {
    try {
      const text = await readFile(this.filePath, 'utf8');
      return { ...empty, ...JSON.parse(text) } as DatabaseShape;
    } catch {
      await this.write(empty);
      return structuredClone(empty);
    }
  }

  async write(data: DatabaseShape): Promise<void> {
    await mkdir(dirname(this.filePath), { recursive: true });
    await writeFile(this.filePath, JSON.stringify(data, null, 2), 'utf8');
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
}
