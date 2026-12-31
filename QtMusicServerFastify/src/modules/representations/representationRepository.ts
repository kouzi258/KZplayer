import type { RepresentationArtifact, RepresentationJob } from './representationTypes.js';

export interface RepresentationRepository {
  initialize(): void;
  close(): void;
  artifact(key: string): RepresentationArtifact | null;
  saveArtifact(artifact: RepresentationArtifact): void;
  touchArtifact(key: string, now: number): void;
  summary(): {count:number; bytes:number; pinned:number};
  listArtifacts(limit?:number,offset?:number): RepresentationArtifact[];
  removeArtifact(key: string): void;
  setPinned(key: string, pinned: boolean): boolean;
  job(key: string): RepresentationJob | null;
  saveJob(job: RepresentationJob): void;
  recoverInterrupted(now: number): void;
}
