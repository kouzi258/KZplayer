import { rm, statfs } from 'node:fs/promises';
import type { RepresentationRepository } from './representationRepository.js';

export class RepresentationJanitor {
  constructor(
    private readonly repository: RepresentationRepository,
    private readonly cacheDir: string,
    private readonly maxBytes: number,
    private readonly minFreeBytes: number,
    private readonly protectedKeys: () => ReadonlySet<string>
  ) {}

  async run(): Promise<void> {
    const artifacts = this.repository.listArtifacts();
    let total = artifacts.reduce((sum, item) => sum + item.fileSize, 0);
    let free = Number.MAX_SAFE_INTEGER;
    try {
      const stats = await statfs(this.cacheDir);
      free = stats.bavail * stats.bsize;
    } catch { /* Capacity limit still applies if the platform cannot report free space. */ }
    const protectedKeys = this.protectedKeys();
    for (const item of [...artifacts].sort((a, b) => a.lastAccessedAt - b.lastAccessedAt)) {
      if (total <= this.maxBytes && free >= this.minFreeBytes) break;
      if (item.pinned || protectedKeys.has(item.artifactKey)) continue;
      await rm(item.absolutePath, { force: true });
      this.repository.removeArtifact(item.artifactKey);
      total -= item.fileSize;
      free += item.fileSize;
    }
  }
}
