import type { RepresentationProfile } from './representationTypes.js';

const ladder = ['speech-saver', 'data-saver', 'balanced'] as const;

// Hints are untrusted observations, never FFmpeg options or source URLs.
export function selectAdaptiveProfile(value: unknown): RepresentationProfile {
  const hints = value && typeof value === 'object' && !Array.isArray(value)
    ? value as Record<string, unknown> : {};
  const number = (key: string, maximum: number) => {
    const raw = hints[key];
    return typeof raw === 'number' && Number.isFinite(raw) && raw >= 0
      ? Math.min(raw, maximum) : 0;
  };
  const throughput = number('throughput_kbps', 1_000_000);
  const stable = number('stable_seconds', 3600);
  const rebuffers = number('rebuffer_count', 100);
  const current = ladder.findIndex((profile) => profile === hints.current_profile);
  // Keep 50% headroom for jitter, concurrent transfers and protocol overhead.
  const capacity = throughput > 0 ? (throughput >= 256 ? 2 : throughput >= 192 ? 1 : 0) : 1;
  if (current < 0) return ladder[Math.min(1, capacity)]!;
  if (rebuffers > 0) return ladder[Math.max(0, Math.min(capacity, current - 1))]!;
  if (capacity < current) return ladder[capacity]!;
  if (capacity > current && stable >= 60 && throughput > 0) return ladder[current + 1]!;
  return ladder[current]!;
}
