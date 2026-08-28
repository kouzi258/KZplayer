import assert from 'node:assert/strict';
import { mkdtemp, readFile, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import test from 'node:test';
import { SqliteDeviceRepository } from '../src/security/sqlite/sqliteDeviceRepository.js';

test('device tokens are hashed, isolated and revocable', async () => {
  const root = await mkdtemp(join(tmpdir(), 'qtmusic-devices-'));
  const databasePath = join(root, 'devices.db');
  const repository = new SqliteDeviceRepository(databasePath);
  const tokenA = 'device-a-token-that-must-never-be-stored';
  const tokenB = 'device-b-token-that-must-never-be-stored';
  try {
    await repository.register({
      deviceId: 'device-a',
      displayName: 'Device A',
      token: tokenA,
      nowMs: 1000
    });
    await repository.register({
      deviceId: 'device-b',
      displayName: 'Device B',
      token: tokenB,
      nowMs: 1000
    });

    assert.equal((await repository.authenticate(tokenA, 2000))?.deviceId, 'device-a');
    assert.equal((await repository.authenticate(tokenB, 2000))?.deviceId, 'device-b');
    assert.equal(await repository.authenticate('wrong-token', 2000), null);
    assert.equal(await repository.revoke('device-a', 3000), true);
    assert.equal(await repository.authenticate(tokenA, 4000), null);
    assert.equal((await repository.authenticate(tokenB, 4000))?.deviceId, 'device-b');

    await repository.close();
    const databaseBytes = await readFile(databasePath);
    assert.equal(databaseBytes.includes(Buffer.from(tokenA)), false);
    assert.equal(databaseBytes.includes(Buffer.from(tokenB)), false);
  } finally {
    await repository.close();
    await rm(root, { recursive: true, force: true });
  }
});
