import assert from 'node:assert/strict';
import test from 'node:test';
import {
  MdnsPublisher,
  type BonjourAdapter,
  type PublishedService
} from '../src/discovery/mdnsPublisher.js';

test('mDNS publishes only public protocol metadata and stops once', async () => {
  const published: Record<string, unknown>[] = [];
  let serviceStops = 0;
  let unpublishes = 0;
  let destroys = 0;
  const service: PublishedService = {
    stop(callback?: () => void) {
      serviceStops += 1;
      callback?.();
    }
  };
  const adapter: BonjourAdapter = {
    publish(options) {
      published.push(options);
      return service;
    },
    unpublishAll(callback?: () => void) {
      unpublishes += 1;
      callback?.();
    },
    destroy(callback?: () => void) {
      destroys += 1;
      callback?.();
    }
  };

  const publisher = new MdnsPublisher({
    identity: {
      serverId: 'server-1',
      displayName: 'Home Library',
      certificatePem: 'not-advertised-cert',
      privateKeyPem: 'not-advertised-key',
      fingerprintSha256: 'not-advertised-fingerprint'
    },
    port: 9001,
    protocolVersion: 1,
    enabled: true,
    createBonjour: () => adapter
  });
  publisher.start();
  assert.deepEqual(published, [{
    name: 'Home Library',
    type: 'qtmusic',
    protocol: 'tcp',
    port: 9001,
    txt: {
      serverId: 'server-1',
      name: 'Home Library',
      protocol: '1',
      tls: 'required',
      port: '9001'
    }
  }]);
  assert.doesNotMatch(JSON.stringify(published), /cert|private|token|fingerprint/i);

  await publisher.stop();
  await publisher.stop();
  assert.equal(serviceStops, 1);
  assert.equal(unpublishes, 1);
  assert.equal(destroys, 1);
});
