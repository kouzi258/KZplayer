import { createHash } from 'node:crypto';
import type { RepresentationProfile } from './representationTypes.js';

export interface RepresentationProfileDefinition {
  id: RepresentationProfile;
  revision: number;
  bitrate: string;
  channels?: number;
  sampleRate?: number;
  contentType: 'audio/mp4';
  extension: 'm4a';
}

const profiles: Record<RepresentationProfile, RepresentationProfileDefinition> = {
  high: { id: 'high', revision: 1, bitrate: '256k', contentType: 'audio/mp4', extension: 'm4a' },
  'data-saver': { id: 'data-saver', revision: 1, bitrate: '96k', contentType: 'audio/mp4', extension: 'm4a' },
  balanced: { id: 'balanced', revision: 1, bitrate: '128k', channels: 2, sampleRate: 48000, contentType: 'audio/mp4', extension: 'm4a' },
  'speech-saver': { id: 'speech-saver', revision: 1, bitrate: '48k', channels: 1, sampleRate: 24000, contentType: 'audio/mp4', extension: 'm4a' }
};

export function parseRepresentationProfile(value: string): RepresentationProfile | null {
  return Object.hasOwn(profiles, value) ? value as RepresentationProfile : null;
}

export function representationProfile(value: RepresentationProfile): RepresentationProfileDefinition {
  return profiles[value];
}

export function representationArtifactKey(
  mediaId: string,
  sourceVersionTag: string,
  profile: RepresentationProfile
): string {
  const definition = representationProfile(profile);
  return createHash('sha256')
    .update(`${mediaId}\0${sourceVersionTag}\0${profile}\0${definition.revision}`)
    .digest('hex');
}
