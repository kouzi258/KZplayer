import assert from 'node:assert/strict';
import { mkdtemp, readFile, readdir, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { Readable } from 'node:stream';
import test from 'node:test';
import { InboxService } from '../src/modules/inbox/inboxService.js';
import { LegacyUploadRepository } from '../src/modules/upload/legacyUploadRepository.js';
import {
  UploadIntakeError,
  UploadIntakeService
} from '../src/modules/upload/uploadIntakeService.js';
import { JsonFileStore } from '../src/storage/jsonStore.js';

async function fixture(overrides: { maxFileBytes?: number; maxAcceptedPerDay?: number } = {}) {
  const root = await mkdtemp(join(tmpdir(), 'qtmusic-upload-intake-'));
  const store = new JsonFileStore(join(root, 'store.json'));
  const repository = new LegacyUploadRepository(store);
  let sequence = 0;
  const intake = new UploadIntakeService(repository, new InboxService(store), {
    uploadDir: join(root, 'uploads'),
    maxFileBytes: overrides.maxFileBytes ?? 1024,
    maxAcceptedPerDay: overrides.maxAcceptedPerDay ?? 5,
    allowedExtensions: ['.mp3', '.flac']
  }, {
    now: () => new Date('2026-09-09T12:00:00.000Z'),
    nextId: () => `upl-${++sequence}`
  });
  return {
    root, store, repository, intake,
    close: () => rm(root, { recursive: true, force: true })
  };
}

test('streamed intake requires an account and writes bounded chunks', async () => {
  const context = await fixture();
  try {
    await assert.rejects(
      context.intake.accept({ actor: null, fileName: 'song.mp3',
        stream: Readable.from([Buffer.from('no account')]) }),
      (error: unknown) => error instanceof UploadIntakeError
        && error.code === 'account_required'
    );

    const chunks = [Buffer.from('first-'), Buffer.from('second-'), Buffer.from('third')];
    const receipt = await context.intake.accept({
      actor: { userId: 'user-1', username: 'alice' },
      fileName: 'song.mp3',
      stream: Readable.from(chunks)
    });
    assert.deepEqual(receipt, {
      uploadId: 'upl-1',
      size: Buffer.concat(chunks).length,
      status: 'pending_review'
    });
    const row = await context.repository.findById('upl-1');
    assert.equal(row?.size, receipt.size);
    assert.equal(row?.storedName, 'upl-1.mp3');
    assert.deepEqual(await readFile(join(context.root, 'uploads', 'upl-1.mp3')), Buffer.concat(chunks));
    assert.equal((await context.store.inbox())[0]?.category, 'upload_received');
  } finally {
    await context.close();
  }
});

test('server rejects unsupported formats before creating an upload record', async () => {
  const context = await fixture();
  try {
    await assert.rejects(
      context.intake.accept({
        actor: { userId: 'user-1', username: 'alice' },
        fileName: 'notes.txt', stream: Readable.from([Buffer.from('text')])
      }),
      (error: unknown) => error instanceof UploadIntakeError
        && error.code === 'unsupported_format'
    );
    assert.deepEqual(await context.store.uploads(), []);
  } finally {
    await context.close();
  }
});

test('size failure removes partial bytes and sends one durable failure message', async () => {
  const context = await fixture({ maxFileBytes: 5 });
  try {
    await assert.rejects(
      context.intake.accept({
        actor: { userId: 'user-1', username: 'alice' },
        fileName: 'large.mp3',
        stream: Readable.from([Buffer.from('1234'), Buffer.from('5678')])
      }),
      (error: unknown) => error instanceof UploadIntakeError
        && error.code === 'size_limit'
    );
    assert.equal((await context.repository.findById('upl-1'))?.status, 'upload_failed');
    assert.deepEqual(await readdir(join(context.root, 'uploads')), []);
    const messages = await context.store.inbox();
    assert.equal(messages.length, 1);
    assert.equal(messages[0]?.category, 'upload_failed');
  } finally {
    await context.close();
  }
});

test('daily quota counts accepted records but not failed intake', async () => {
  const context = await fixture({ maxAcceptedPerDay: 1, maxFileBytes: 5 });
  try {
    await assert.rejects(context.intake.accept({
      actor: { userId: 'user-1', username: 'alice' },
      fileName: 'failed.mp3', stream: Readable.from([Buffer.from('too-large')])
    }));
    await context.intake.accept({
      actor: { userId: 'user-1', username: 'alice' },
      fileName: 'accepted.mp3', stream: Readable.from([Buffer.from('1234')])
    });
    await assert.rejects(
      context.intake.accept({
        actor: { userId: 'user-1', username: 'alice' },
        fileName: 'second.mp3', stream: Readable.from([Buffer.from('1234')])
      }),
      (error: unknown) => error instanceof UploadIntakeError
        && error.code === 'daily_quota'
    );
    assert.equal((await context.store.uploads()).length, 2);
  } finally {
    await context.close();
  }
});

test('notification failure does not discard an accepted upload', async () => {
  const context = await fixture();
  try {
    const intake = new UploadIntakeService(context.repository, {
      createPrivate: async () => { throw new Error('inbox unavailable'); }
    }, {
      uploadDir: join(context.root, 'uploads'),
      maxFileBytes: 1024,
      maxAcceptedPerDay: 5,
      allowedExtensions: ['.mp3']
    }, {
      now: () => new Date('2026-09-09T12:00:00.000Z'),
      nextId: () => 'upl-notify'
    });
    const receipt = await intake.accept({
      actor: { userId: 'user-1', username: 'alice' },
      fileName: 'song.mp3', stream: Readable.from([Buffer.from('audio')])
    });
    assert.equal(receipt.status, 'pending_review');
    assert.equal((await context.repository.findById('upl-notify'))?.status, 'pending_review');
    assert.deepEqual(await readFile(join(context.root, 'uploads', 'upl-notify.mp3')),
      Buffer.from('audio'));
  } finally {
    await context.close();
  }
});
