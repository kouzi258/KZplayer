import assert from 'node:assert/strict';
import { access, mkdtemp, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import test from 'node:test';
import { buildApp } from '../src/app.js';
import { hashPassword } from '../src/security/passwordHasher.js';
import { pairTestDevice } from './testDevice.js';

type Runtime = Awaited<ReturnType<typeof buildApp>>;

function multipart(filename: string, bytes: Buffer) {
  const boundary = 'qtmusic-e2e-boundary';
  const head = Buffer.from(
    `--${boundary}\r\nContent-Disposition: form-data; name="file"; filename="${filename}"\r\n`
    + 'Content-Type: audio/mpeg\r\n\r\n'
  );
  const body = Buffer.concat([head, bytes, Buffer.from(`\r\n--${boundary}--\r\n`)]);
  return { body, contentType: `multipart/form-data; boundary=${boundary}` };
}

async function login(runtime: Runtime, username: string, password: string, deviceId: string) {
  const device = await pairTestDevice(runtime.app, runtime.pairing, deviceId);
  const response = await runtime.app.inject({
    method: 'POST', url: '/v1/session/login',
    headers: { authorization: device }, payload: { username, password }
  });
  assert.equal(response.statusCode, 200);
  return `Bearer ${response.json().payload.accessToken as string}`;
}

async function upload(runtime: Runtime, authorization: string, filename: string, bytes: Buffer) {
  const form = multipart(filename, bytes);
  const response = await runtime.app.inject({
    method: 'POST', url: '/upload',
    headers: { authorization, 'content-type': form.contentType }, payload: form.body
  });
  assert.equal(response.statusCode, 200, response.body);
  assert.equal(response.json().payload.status, 'pending_review');
  return response.json().payload.upload_id as string;
}

async function proposeTag(
  runtime: Runtime,
  uploadId: string,
  operationId: string,
  title: string,
  prominence: 'primary' | 'secondary' = 'secondary'
) {
  return runtime.tagProposals.submit({
    actorId: 'account-uploader', operationId, uploadId,
    enteredTitle: title, requestedProminence: prominence
  });
}

async function fixture() {
  const root = await mkdtemp(join(tmpdir(), 'qtmusic-publication-e2e-'));
  const previous = new Map<string, string | undefined>();
  const values = {
    QTMUSIC_DATA_DIR: root,
    QTMUSIC_STORAGE_DRIVER: 'json',
    QTMUSIC_CATALOG_RESCAN_SECONDS: '3600',
    QTMUSIC_UPLOAD_MAX_BYTES: '2097152',
    QTMUSIC_UPLOADS_PER_DAY: '20',
    QTMUSIC_MDNS_ENABLED: 'false'
  };
  for (const [name, value] of Object.entries(values)) {
    previous.set(name, process.env[name]);
    process.env[name] = value;
  }
  const runtime = await buildApp();
  await runtime.accounts.create({
    userId: 'account-uploader', username: 'uploader',
    passwordHash: await hashPassword('uploader-secret'), displayName: 'Uploader', role: 'user'
  });
  await runtime.accounts.create({
    userId: 'account-owner', username: 'owner',
    passwordHash: await hashPassword('owner-secret'), displayName: 'Owner', role: 'owner'
  });
  return {
    ...runtime,
    root,
    async close() {
      await runtime.app.close();
      for (const [name, value] of previous) {
        if (value === undefined) delete process.env[name];
        else process.env[name] = value;
      }
      await rm(root, { recursive: true, force: true });
    }
  };
}

test('reviewed upload publishes to catalog, Range stream, download, and inbox once', async () => {
  const runtime = await fixture();
  try {
    const uploader = await login(runtime, 'uploader', 'uploader-secret', 'uploader-device');
    const owner = await login(runtime, 'owner', 'owner-secret', 'owner-device');
    const bytes = Buffer.from('ID3\x04\x00\x00qtmusic-reviewed-audio-fixture');
    const uploadId = await upload(runtime, uploader, 'Artist - Accepted.mp3', bytes);

    const denied = await runtime.app.inject({
      method: 'GET', url: '/v1/admin/uploads', headers: { authorization: uploader }
    });
    assert.equal(denied.statusCode, 403);
    const pending = await runtime.app.inject({
      method: 'GET', url: '/v1/admin/uploads', headers: { authorization: owner }
    });
    assert.equal(pending.statusCode, 200);
    assert.ok(pending.json().payload.uploads.some(
      (item: { uploadId: string }) => item.uploadId === uploadId));

    const approveRequest = {
      method: 'POST' as const,
      url: `/v1/admin/uploads/${uploadId}/approve`,
      headers: { authorization: owner }, payload: { operationId: `approve-${uploadId}` }
    };
    const approved = await runtime.app.inject(approveRequest);
    assert.equal(approved.statusCode, 200, approved.body);
    assert.equal(approved.json().payload.status, 'approved');
    const repeated = await runtime.app.inject(approveRequest);
    assert.equal(repeated.statusCode, 200);
    const mediaId = approved.json().payload.publishedMediaId as string;
    assert.ok(mediaId);

    const catalog = await runtime.app.inject({
      method: 'GET', url: '/catalog/snapshot', headers: { authorization: uploader }
    });
    assert.equal(catalog.statusCode, 200);
    assert.ok(catalog.json().payload.list.some(
      (item: { music_id: string }) => item.music_id === mediaId));

    const ranged = await runtime.app.inject({
      method: 'GET', url: `/media/stream/${mediaId}`,
      headers: { authorization: uploader, range: 'bytes=2-8' }
    });
    assert.equal(ranged.statusCode, 206);
    assert.deepEqual(ranged.rawPayload, bytes.subarray(2, 9));
    const downloaded = await runtime.app.inject({
      method: 'GET', url: `/media/download/${mediaId}`,
      headers: { authorization: uploader }
    });
    assert.equal(downloaded.statusCode, 200);
    assert.deepEqual(downloaded.rawPayload, bytes);

    const inbox = await runtime.app.inject({
      method: 'GET', url: '/v1/inbox?limit=200', headers: { authorization: uploader }
    });
    const categories = inbox.json().payload.items.map(
      (item: { category: string }) => item.category);
    assert.equal(categories.filter((item: string) => item === 'upload_received').length, 1);
    assert.equal(categories.filter((item: string) => item === 'upload_approved').length, 1);

  } finally {
    await runtime.close();
  }
});

test('publication assigns only resolved upload tags and includes one combined inbox summary', async () => {
  const runtime = await fixture();
  try {
    const uploader = await login(runtime, 'uploader', 'uploader-secret', 'tag-uploader');
    const owner = await login(runtime, 'owner', 'owner-secret', 'tag-owner');
    const uploadId = await upload(
      runtime, uploader, 'Artist - Tagged.mp3', Buffer.from('ID3tagged-fixture'));

    const target = await runtime.tagCatalog.createOrUpdate({
      title: 'Electronic', actorId: 'account-owner'
    });
    const accepted = await proposeTag(runtime, uploadId, 'tag-accept', 'Jazz', 'primary');
    const merged = await proposeTag(runtime, uploadId, 'tag-merge', 'EDM', 'secondary');
    const rejected = await proposeTag(runtime, uploadId, 'tag-reject', 'Wrong', 'primary');
    await proposeTag(runtime, uploadId, 'tag-pending', 'Later', 'secondary');
    await runtime.tagProposals.review({
      proposalId: accepted.proposalId, reviewerId: 'account-owner',
      decision: { kind: 'accept' }
    });
    await runtime.tagProposals.review({
      proposalId: merged.proposalId, reviewerId: 'account-owner',
      decision: { kind: 'merge', targetTagKey: target.tagKey }
    });
    await runtime.tagProposals.review({
      proposalId: rejected.proposalId, reviewerId: 'account-owner',
      decision: { kind: 'reject', reason: 'not a useful label' }
    });
    assert.equal((await runtime.app.qt.store.musicTags()).length, 0);

    const request = {
      method: 'POST' as const,
      url: `/v1/admin/uploads/${uploadId}/approve`,
      headers: { authorization: owner }, payload: { operationId: `approve-${uploadId}` }
    };
    const approved = await runtime.app.inject(request);
    assert.equal(approved.statusCode, 200, approved.body);
    assert.equal(approved.json().payload.status, 'approved');
    assert.equal((await runtime.app.inject(request)).statusCode, 200);

    const mediaId = approved.json().payload.publishedMediaId as string;
    const assigned = await runtime.trackTags.forSong(mediaId);
    assert.deepEqual(assigned.map((item) => ({
      title: item.tag.title,
      prominence: item.assignment.prominence,
      source: item.assignment.source
    })), [
      { title: 'Jazz', prominence: 'primary', source: 'moderation' },
      { title: 'Electronic', prominence: 'secondary', source: 'moderation' }
    ]);

    const inbox = await runtime.app.inject({
      method: 'GET', url: '/v1/inbox?limit=200', headers: { authorization: uploader }
    });
    const messages = inbox.json().payload.items.filter(
      (item: { category: string }) => item.category === 'upload_approved');
    assert.equal(messages.length, 1);
    assert.deepEqual(messages[0].payload.tagProposals.counts, {
      accepted: 1, merged: 1, rejected: 1, pending: 1
    });
    assert.match(messages[0].body, /标签：通过 1，合并 1，拒绝 1，待审 1/);
  } finally {
    await runtime.close();
  }
});

test('fourth primary proposal fails publication without partial tag assignments', async () => {
  const runtime = await fixture();
  try {
    const uploader = await login(runtime, 'uploader', 'uploader-secret', 'limit-uploader');
    const owner = await login(runtime, 'owner', 'owner-secret', 'limit-owner');
    const uploadId = await upload(
      runtime, uploader, 'Artist - TooManyTags.mp3', Buffer.from('ID3too-many-tags'));
    for (let index = 1; index <= 4; index += 1) {
      const proposal = await proposeTag(
        runtime, uploadId, `primary-${index}`, `Primary ${index}`, 'primary');
      await runtime.tagProposals.review({
        proposalId: proposal.proposalId, reviewerId: 'account-owner',
        decision: { kind: 'accept' }
      });
    }

    const response = await runtime.app.inject({
      method: 'POST', url: `/v1/admin/uploads/${uploadId}/approve`,
      headers: { authorization: owner }, payload: { operationId: `approve-${uploadId}` }
    });
    assert.equal(response.statusCode, 200, response.body);
    assert.equal(response.json().payload.status, 'publishing_failed');
    assert.match(response.json().payload.detail, /at most 3 primary tags/i);
    assert.equal((await runtime.app.qt.store.musicTags()).length, 0);
  } finally {
    await runtime.close();
  }
});

test('rejection removes quarantine bytes and notifies the uploader with reason once', async () => {
  const runtime = await fixture();
  try {
    const uploader = await login(runtime, 'uploader', 'uploader-secret', 'reject-uploader');
    const owner = await login(runtime, 'owner', 'owner-secret', 'reject-owner');
    const uploadId = await upload(
      runtime, uploader, 'Artist - Rejected.mp3', Buffer.from('ID3rejected-fixture'));
    await proposeTag(runtime, uploadId, 'rejected-upload-tag', 'Still review me');
    const row = (await runtime.app.qt.store.uploads()).find((item) => item.uploadId === uploadId);
    assert.ok(row);
    const quarantinePath = join(runtime.config.uploadDir, row.storedName);

    const request = {
      method: 'POST' as const,
      url: `/v1/admin/uploads/${uploadId}/reject`,
      headers: { authorization: owner },
      payload: { operationId: `reject-${uploadId}`, reason: 'metadata mismatch' }
    };
    const rejected = await runtime.app.inject(request);
    assert.equal(rejected.statusCode, 200, rejected.body);
    assert.equal(rejected.json().payload.status, 'rejected');
    assert.equal((await runtime.app.inject(request)).statusCode, 200);
    await assert.rejects(access(quarantinePath));
    const proposals = await runtime.tagProposals.forUpload(uploadId, 'account-uploader');
    assert.equal(proposals[0]?.state, 'pending');

    const inbox = await runtime.app.inject({
      method: 'GET', url: '/v1/inbox?limit=200', headers: { authorization: uploader }
    });
    const messages = inbox.json().payload.items.filter(
      (item: { category: string }) => item.category === 'upload_rejected');
    assert.equal(messages.length, 1);
    assert.match(messages[0].body, /metadata mismatch/);
    assert.equal(messages[0].payload.tagProposals.counts.pending, 1);
  } finally {
    await runtime.close();
  }
});

test('authenticated multipart chunks can resume and replay the final receipt', async () => {
  const runtime = await fixture();
  try {
    const authorization = await login(runtime, 'uploader', 'uploader-secret', 'chunk-device');
    const first = Buffer.alloc(1024 * 1024, 97);
    const last = Buffer.from('xyz');
    const send = async (offset: number, bytes: Buffer) => {
      const form = multipart('Artist - Resume.flac', bytes);
      const response = await runtime.app.inject({
        method: 'POST', url: '/v1/uploads/parts',
        headers: {
          authorization, 'content-type': form.contentType,
          'x-qtmusic-transfer': 'f814a556-3559-4e08-947a-78c8295a0194',
          'x-qtmusic-offset': String(offset), 'x-qtmusic-total': String(first.length + last.length),
          ...(offset > 0 ? { 'x-qtmusic-part-size': String(4 * 1024 * 1024) } : {})
        },
        payload: form.body
      });
      assert.equal(response.statusCode, 200, response.body);
      assert.equal(response.headers['x-qtmusic-max-part'], String(4 * 1024 * 1024));
      return response.json().payload;
    };
    const progress = await send(0, first);
    assert.equal(progress.status, 'receiving');
    assert.equal(progress.received_bytes, first.length);
    const receipt = await send(progress.received_bytes, last);
    assert.equal(receipt.status, 'pending_review');
    assert.equal(receipt.received_bytes, first.length + last.length);
    assert.deepEqual(await send(progress.received_bytes, last), receipt);
  } finally {
    await runtime.close();
  }
});
