import { createHash } from 'node:crypto';
import type { RepresentationProfile } from './representationTypes.js';

export interface RepresentationProfileDefinition {
  id: RepresentationProfile;
  revision: number;
  bitrate: string;
  contentType: 'audio/mp4';
  extension: 'm4a';
}

const profiles: Record<RepresentationProfile, RepresentationProfileDefinition> = {
  high: { id: 'high', revision: 1, bitrate: '256k', contentType: 'audio/mp4', extension: 'm4a' },
  'data-saver': { id: 'data-saver', revision: 1, bitrate: '96k', contentType: 'audio/mp4', extension: 'm4a' }
};

export function parseRepresentationProfile(value: string): RepresentationProfile | null {
  return value === 'high' || value === 'data-saver' ? value : null;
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
