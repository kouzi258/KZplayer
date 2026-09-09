import assert from 'node:assert/strict';
import test from 'node:test';
import argon2 from 'argon2';
import Fastify from 'fastify';
import { bootstrapRoutes } from '../src/modules/bootstrap/bootstrapRoutes.js';
import type {
  BootstrapOwnerResult,
  BootstrapRepository,
  BootstrapStatusRecord
} from '../src/modules/bootstrap/bootstrapRepository.js';
import { BootstrapService } from '../src/modules/bootstrap/bootstrapService.js';

class MemoryBootstrapRepository implements BootstrapRepository {
  state: BootstrapStatusRecord = {
    initialized: false,
    codeDigest: null,
    failedAttempts: 0,
    blockedUntilMs: 0
  };
  owners: Array<{ userId: string; username: string; passwordHash: string }> = [];
  audit: Array<{ event: string; details: Record<string, unknown> }> = [];
  private queue = Promise.resolve();

  async initializeCode(codeDigest: string): Promise<boolean> {
    if (this.state.codeDigest || this.state.initialized) return false;
    this.state.codeDigest = codeDigest;
    return true;
  }

  async status(): Promise<BootstrapStatusRecord> {
    return { ...this.state };
  }

  async createOwner(
    input: Parameters<BootstrapRepository['createOwner']>[0]
  ): Promise<BootstrapOwnerResult> {
    const operation = this.queue.then(async (): Promise<BootstrapOwnerResult> => {
      if (this.state.initialized || !this.state.codeDigest) return { kind: 'initialized' };
      if (this.state.blockedUntilMs > input.nowMs) {
        return { kind: 'rate-limited', retryAfterMs: this.state.blockedUntilMs - input.nowMs };
      }
      if (!await argon2.verify(this.state.codeDigest, input.code)) {
        this.state.failedAttempts += 1;
        this.audit.push({ event: 'owner_bootstrap_rejected', details: { reason: 'invalid-code' } });
        if (this.state.failedAttempts >= input.maxAttempts) {
          this.state.failedAttempts = 0;
          this.state.blockedUntilMs = input.nowMs + input.blockMs;
          return { kind: 'rate-limited', retryAfterMs: input.blockMs };
        }
        return { kind: 'invalid-code' };
      }
      this.owners.push({
        userId: input.owner.userId,
        username: input.owner.username,
        passwordHash: input.owner.passwordHash
      });
      this.state = { initialized: true, codeDigest: null, failedAttempts: 0, blockedUntilMs: 0 };
      this.audit.push({ event: 'owner_bootstrap_completed', details: { userId: input.owner.userId } });
      return { kind: 'created', userId: input.owner.userId };
    });
    this.queue = operation.then(() => undefined, () => undefined);
    return operation;
  }
}

test('owner bootstrap is one-time and atomic under concurrent requests', async () => {
  const repository = new MemoryBootstrapRepository();
  const service = new BootstrapService(repository, { maxAttempts: 3, blockMs: 10_000 });
  const code = await service.prepare();
  assert.ok(code);

  const app = Fastify();
  await app.register(bootstrapRoutes(service));
  const before = await app.inject({ method: 'GET', url: '/v1/bootstrap/status' });
  assert.equal(before.statusCode, 200);
  assert.equal(before.json().payload.initialized, false);

  const body = { code, password: 'correct-horse-battery', displayName: 'Owner' };
  const responses = await Promise.all([
    app.inject({ method: 'POST', url: '/v1/bootstrap/owner', payload: { ...body, username: 'owner-a' } }),
    app.inject({ method: 'POST', url: '/v1/bootstrap/owner', payload: { ...body, username: 'owner-b' } })
  ]);
  assert.deepEqual(responses.map((response) => response.statusCode).sort(), [200, 409]);
  assert.equal(repository.owners.length, 1);
  assert.notEqual(repository.owners[0].passwordHash, body.password);
  assert.equal(await argon2.verify(repository.owners[0].passwordHash, body.password), true);

  const replay = await app.inject({
    method: 'POST',
    url: '/v1/bootstrap/owner',
    payload: { ...body, username: 'owner-c' }
  });
  assert.equal(replay.statusCode, 409);
  assert.equal(JSON.stringify(repository.audit).includes(code), false);
  assert.equal(JSON.stringify(repository.audit).includes(body.password), false);
  await app.close();
});

test('invalid bootstrap attempts are rate limited without exposing secrets', async () => {
  const repository = new MemoryBootstrapRepository();
  const service = new BootstrapService(repository, { maxAttempts: 2, blockMs: 10_000 });
  const code = await service.prepare();
  assert.ok(code);
  const app = Fastify();
  await app.register(bootstrapRoutes(service));
  const payload = { code: '00000000', username: 'owner', password: 'correct-horse-battery' };
  const first = await app.inject({ method: 'POST', url: '/v1/bootstrap/owner', payload });
  const second = await app.inject({ method: 'POST', url: '/v1/bootstrap/owner', payload });
  assert.equal(first.statusCode, 401);
  assert.equal(second.statusCode, 429);
  assert.equal(JSON.stringify(repository.audit).includes(payload.code), false);
  assert.equal(JSON.stringify(repository.audit).includes(payload.password), false);
  await app.close();
});
