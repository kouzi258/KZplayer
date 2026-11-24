import assert from 'node:assert/strict';
import test from 'node:test';
import { selectAdaptiveProfile } from '../src/modules/representations/adaptiveStreamingPolicy.js';

test('automatic audio starts conservatively and reserves half the measured bandwidth', () => {
  assert.equal(selectAdaptiveProfile(undefined), 'data-saver');
  assert.equal(selectAdaptiveProfile({ throughput_kbps: 110 }), 'speech-saver');
  assert.equal(selectAdaptiveProfile({ throughput_kbps: 200 }), 'data-saver');
  assert.equal(selectAdaptiveProfile({ throughput_kbps: 10000 }), 'data-saver');
});

test('buffering downgrades immediately; recovery requires sixty seconds and one step at a time', () => {
  assert.equal(selectAdaptiveProfile({ current_profile: 'balanced', rebuffer_count: 1 }), 'data-saver');
  assert.equal(selectAdaptiveProfile({ current_profile: 'data-saver', rebuffer_count: 1 }), 'speech-saver');
  assert.equal(selectAdaptiveProfile({ current_profile: 'speech-saver', rebuffer_count: 10 }), 'speech-saver');
  assert.equal(selectAdaptiveProfile({ current_profile: 'speech-saver', throughput_kbps: 500, stable_seconds: 59 }), 'speech-saver');
  assert.equal(selectAdaptiveProfile({ current_profile: 'speech-saver', throughput_kbps: 500, stable_seconds: 60 }), 'data-saver');
  assert.equal(selectAdaptiveProfile({ current_profile: 'data-saver', throughput_kbps: 500, stable_seconds: 60 }), 'balanced');
  assert.equal(selectAdaptiveProfile({ current_profile: 'balanced', throughput_kbps: 80 }), 'speech-saver');
});

test('untrusted network hints cannot select original or inject encoding parameters', () => {
  for (const value of [null, [], 'high', { throughput_kbps: -1 }, { throughput_kbps: '500' },
    { current_profile: 'original', stable_seconds: Infinity }, { throughput_kbps: NaN }]) {
    assert.equal(selectAdaptiveProfile(value), 'data-saver');
  }
});
