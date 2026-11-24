import assert from 'node:assert/strict';
import test from 'node:test';
import Fastify from 'fastify';
import { healthRoutes } from '../src/modules/health/healthRoutes.js';

test('ready endpoint reports dependencies using HTTP status, legacy health retains 200', async () => {
  let storage = true;
  let catalog = true;
  const app = Fastify();
  await app.register(healthRoutes({
    storageReady: async () => storage, catalogReadable: () => catalog
  }));
  try {
    const ready = await app.inject('/health/ready');
    assert.equal(ready.statusCode, 200);
    assert.equal(ready.headers['cache-control'], 'no-store');
    assert.deepEqual(ready.json().payload, {
      status: 'ready', alive: true, ready: true, degraded: false,
      dependencies: { storage: 'ready', catalog: 'ready' }
    });
    storage = false;
    const degraded = await app.inject('/health/ready');
    assert.equal(degraded.statusCode, 503);
    assert.equal(degraded.json().payload.dependencies.storage, 'unavailable');
    const legacy = await app.inject('/health');
    assert.equal(legacy.statusCode, 200);
    assert.equal(legacy.json().payload.ready, false);
    storage = true;
    catalog = false;
    const scanning = await app.inject('/health/ready');
    assert.equal(scanning.statusCode, 503);
    assert.deepEqual(scanning.json().payload.dependencies, { storage: 'ready', catalog: 'unavailable' });
    catalog = true;
    assert.equal((await app.inject('/health/ready')).statusCode, 200);
  } finally { await app.close(); }
});

test('backend exceptions are degraded, never leaked or returned as an unhandled 500', async () => {
  const secret = 'database password=must-not-leak';
  for (const storageReady of [
    () => { throw new Error(secret); },
    async () => { throw new Error(secret); }
  ]) {
    const app = Fastify();
    await app.register(healthRoutes({
      storageReady, catalogReadable: () => { throw new Error(secret); }
    }));
    try {
      const result = await app.inject('/health/ready');
      assert.equal(result.statusCode, 503);
      assert.equal(result.body.includes(secret), false);
      assert.deepEqual(result.json().payload.dependencies, { storage: 'unavailable', catalog: 'unavailable' });
      const live = await app.inject('/health/live');
      assert.equal(live.statusCode, 200);
      assert.equal(live.json().payload.status, 'alive');
    } finally { await app.close(); }
  }
});

test('hung storage has a bounded response and repeated probes do not queue more backend work',
  { timeout: 3000 }, async () => {
    let calls = 0;
    let release!: (ready: boolean) => void;
    const hung = new Promise<boolean>((resolve) => { release = resolve; });
    const app = Fastify();
    await app.register(healthRoutes({
      timeoutMs: 30,
      storageReady: () => { calls++; return calls === 1 ? hung : Promise.resolve(true); },
      catalogReadable: () => true
    }));
    try {
      await app.ready();
      const probes = Array.from({ length: 12 }, () => app.inject('/health/ready'));
      const live = await app.inject('/health/live');
      assert.equal(live.statusCode, 200);
      const results = await Promise.all(probes);
      assert.ok(results.every((result) => result.statusCode === 503));
      assert.equal(calls, 1);
      for (let i = 0; i < 10; i++) {
        assert.equal((await app.inject('/health/ready')).statusCode, 503);
      }
      assert.equal(calls, 1, 'timing out HTTP responses must not clear the underlying single flight');
      release(true);
      // Let the actual backend settlement free the single-flight slot.
      await new Promise<void>((resolve) => setImmediate(resolve));
      assert.equal((await app.inject('/health/ready')).statusCode, 200);
      assert.equal(calls, 2);
    } finally { release(false); await app.close(); }
  });

test('simultaneous healthy probes share work', async () => {
  let calls = 0;
  let release!: (ready: boolean) => void;
  const pending = new Promise<boolean>((resolve) => { release = resolve; });
  const app = Fastify();
  await app.register(healthRoutes({
    storageReady: () => { calls++; return pending; }, catalogReadable: () => true
  }));
  try {
    await app.ready();
    const a = app.inject('/health/ready');
    const b = app.inject('/health');
    await new Promise<void>((resolve) => setImmediate(resolve));
    assert.equal(calls, 1);
    release(true);
    assert.equal((await a).statusCode, 200);
    assert.equal((await b).json().payload.ready, true);
  } finally { release(false); await app.close(); }
});

test('a backend rejection after timeout is contained and permits the next probe to recover',
  { timeout: 3000 }, async () => {
    let calls = 0;
    let reject!: (reason: Error) => void;
    const pending = new Promise<boolean>((_resolve, rejectPromise) => { reject = rejectPromise; });
    const app = Fastify();
    await app.register(healthRoutes({
      timeoutMs: 20,
      storageReady: () => ++calls === 1 ? pending : Promise.resolve(true),
      catalogReadable: () => true
    }));
    try {
      const first = await app.inject('/health');
      assert.equal(first.statusCode, 200);
      assert.equal(first.json().payload.status, 'degraded');
      reject(new Error('late connection failure containing private details'));
      await new Promise<void>((resolve) => setImmediate(resolve));
      const second = await app.inject('/health/ready');
      assert.equal(second.statusCode, 200);
      assert.equal(calls, 2);
      assert.equal(second.body.includes('private details'), false);
    } finally { await app.close(); }
  });
