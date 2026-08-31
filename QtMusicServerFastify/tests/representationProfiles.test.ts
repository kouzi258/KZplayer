import assert from 'node:assert/strict';
import test from 'node:test';
import {
  parseRepresentationProfile,
  representationArtifactKey,
  representationProfile
} from '../src/modules/representations/representationProfiles.js';

test('representation profiles are explicit and revisioned', () => {
  assert.equal(representationProfile('high').bitrate, '256k');
  assert.equal(representationProfile('data-saver').bitrate, '96k');
  assert.equal(parseRepresentationProfile('original'), null);
  assert.equal(parseRepresentationProfile('high'), 'high');
  assert.notEqual(
    representationArtifactKey('one', 'v1', 'high'),
    representationArtifactKey('one', 'v1', 'data-saver')
  );
});
