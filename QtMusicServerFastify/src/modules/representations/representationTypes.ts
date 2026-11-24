import type { ReadStream } from 'node:fs';
import type { NormalizedByteRange } from '../media/byteRangeParser.js';

export type RepresentationProfile = 'high' | 'data-saver' | 'balanced' | 'speech-saver';
export type RepresentationJobState = 'queued' | 'running' | 'failed' | 'completed';

export interface RepresentationArtifact {
  artifactKey: string;
  mediaId: string;
  sourceVersionTag: string;
  profile: RepresentationProfile;
  profileRevision: number;
  absolutePath: string;
  fileSize: number;
  contentType: string;
  versionTag: string;
  createdAt: number;
  lastAccessedAt: number;
  pinned: boolean;
}

export interface RepresentationJob {
  artifactKey: string;
  mediaId: string;
  sourceVersionTag: string;
  profile: RepresentationProfile;
  state: RepresentationJobState;
  attempts: number;
  error: string;
  updatedAt: number;
}

export interface RepresentationFallback {
  mediaId: string;
  actualProfile: string;
  streamUrl: string;
  downloadUrl: string;
  versionTag: string;
  contentType: string;
  fileSize: number;
}

export interface RepresentationResult {
  state: 'ready' | 'preparing' | 'failed' | 'unavailable';
  requestedProfile: RepresentationProfile;
  actualProfile: string;
  artifact?: RepresentationArtifact;
  fallback: RepresentationFallback;
  message?: string;
  retryAfterSeconds?: number;
}

export interface OpenRepresentation {
  artifact: RepresentationArtifact;
  stream: ReadStream;
  range?: NormalizedByteRange;
}
