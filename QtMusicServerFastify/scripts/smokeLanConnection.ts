import { generateKeyPairSync } from 'node:crypto';
import { proof } from '../deployment/admin-proof.mjs';
import { randomBytes } from 'node:crypto';
import { mkdtemp, mkdir, rm, writeFile } from 'node:fs/promises';
import { request as httpRequest } from 'node:http';
import { request as httpsRequest } from 'node:https';
import { createServer } from 'node:net';
import { join } from 'node:path';
import { spawn, type ChildProcessWithoutNullStreams } from 'node:child_process';
import { tmpdir } from 'node:os';

type Response = {
  status: number;
  headers: Record<string, string | string[] | undefined>;
  body: Buffer;
  fingerprint: string;
};

function freePort(): Promise<number> {
  return new Promise((resolve, reject) => {
    const server = createServer();
    server.once('error', reject);
    server.listen(0, '127.0.0.1', () => {
      const address = server.address();
      const port = typeof address === 'object' && address ? address.port : 0;
      server.close((error) => error ? reject(error) : resolve(port));
    });
  });
}

function call(
  url: URL,
  options: { method?: string; headers?: Record<string, string>; body?: Buffer } = {}
): Promise<Response> {
  return new Promise((resolve, reject) => {
    const transport = url.protocol === 'https:' ? httpsRequest : httpRequest;
    const request = transport(url, {
      method: options.method ?? 'GET',
      headers: options.headers,
      rejectUnauthorized: false
    }, (response) => {
      const chunks: Buffer[] = [];
      const socket = response.socket as (typeof response.socket & {
        getPeerCertificate?: () => { fingerprint256?: string };
      }) | null;
      const fingerprint = socket?.getPeerCertificate?.().fingerprint256?.toLowerCase() ?? '';
      response.on('data', (chunk: Buffer) => chunks.push(chunk));
      response.once('error', reject);
      response.once('end', () => {
        resolve({
          status: response.statusCode ?? 0,
          headers: response.headers,
          body: Buffer.concat(chunks),
          fingerprint
        });
      });
    });
    request.once('error', reject);
    if (options.body) request.write(options.body);
    request.end();
  });
}

async function waitForHealth(url: URL, process: ChildProcessWithoutNullStreams): Promise<void> {
  const deadline = Date.now() + 15_000;
  let lastError = '';
  while (Date.now() < deadline) {
    if (process.exitCode !== null) throw new Error(`server exited with ${process.exitCode}`);
    try {
      if ((await call(url)).status === 200) return;
    } catch (error) {
      lastError = error instanceof Error ? error.message : String(error);
      // The process may still be generating its first TLS identity.
    }
    await new Promise((resolve) => setTimeout(resolve, 75));
  }
  throw new Error(`server health check timed out: ${lastError}`);
}

function json<T>(response: Response): T {
  return JSON.parse(response.body.toString('utf8')) as T;
}

function redact(text: string): string {
  return text
    .replace(/Bearer\s+[A-Za-z0-9._~+/=-]+/gi, 'Bearer <redacted>')
    .replace(/("token"\s*:\s*")[^"]+("?)/gi, '$1<redacted>$2')
    .replace(/-----BEGIN [^-]*PRIVATE KEY-----[\s\S]*?-----END [^-]*PRIVATE KEY-----/g,
      '<redacted-private-key>');
}

const root = await mkdtemp(join(tmpdir(), 'qtmusic-lan-smoke-'));
let child: ChildProcessWithoutNullStreams | null = null;
let output = '';
let token = '';
try {
  const [serverPort, adminPort] = await Promise.all([freePort(), freePort()]);
  const musicDirectory = join(root, 'music');
  await mkdir(musicDirectory, { recursive: true });
  const fixture = randomBytes(192 * 1024 + 31);
  await writeFile(join(musicDirectory, 'Smoke Track.mp3'), fixture);

  const serverUrl = new URL(`https://127.0.0.1:${serverPort}/`);
  const { publicKey,privateKey }=generateKeyPairSync('ed25519');
  const adminUrl = new URL(`http://127.0.0.1:${adminPort}/`);
  child = spawn(process.execPath, ['dist/main.js'], {
    cwd: process.cwd(),
    env: {
      ...process.env,
      QTMUSIC_SERVER_HOST: '127.0.0.1',
      QTMUSIC_SERVER_PORT: String(serverPort),
      QTMUSIC_ADMIN_PORT: String(adminPort),
      QTMUSIC_ADMIN_PUBLIC_KEY: publicKey.export({format:'der',type:'spki'}).toString('base64'),
      QTMUSIC_PUBLIC_BASE_URL: serverUrl.href.replace(/\/$/, ''),
      QTMUSIC_DATA_DIR: root,
      QTMUSIC_STORAGE_DRIVER: 'json',
      QTMUSIC_MDNS_ENABLED: 'false',
      QTMUSIC_CATALOG_RESCAN_SECONDS: '1',
      QTMUSIC_PROTOCOL_VERSION: '1'
    }
  });
  child.stdout.on('data', (chunk: Buffer) => { output += chunk.toString('utf8'); });
  child.stderr.on('data', (chunk: Buffer) => { output += chunk.toString('utf8'); });
  await waitForHealth(new URL('/health', serverUrl), child);

  const adminPage = await call(adminUrl,{headers:proof(privateKey,'GET','/')});
  const csrfMatch = /const csrf=("(?:[^"\\]|\\.)*");/.exec(adminPage.body.toString('utf8'));
  if (adminPage.status !== 200 || !csrfMatch) throw new Error('admin CSRF token unavailable');
  const csrf = JSON.parse(csrfMatch[1]) as string;
  const pairing = await call(new URL('/api/pairing-code', adminUrl), {
    method: 'POST',
    headers: { ...proof(privateKey,'POST','/api/pairing-code'),'x-qtmusic-csrf': csrf }
  });
  const code = json<{ payload: { code: string } }>(pairing).payload.code;

  const info = await call(new URL('/connection/info', serverUrl));
  const infoPayload = json<{ payload: { serverId: string; certificateFingerprint: string } }>(info).payload;
  if (!info.fingerprint || info.fingerprint !== infoPayload.certificateFingerprint) {
    throw new Error('TLS peer fingerprint does not match connection metadata');
  }

  const pairBody = Buffer.from(JSON.stringify({
    code,
    deviceId: 'lan-smoke-device',
    displayName: 'LAN smoke device',
    protocolVersion: 1
  }));
  const paired = await call(new URL('/connection/pair', serverUrl), {
    method: 'POST',
    headers: { 'content-type': 'application/json', 'content-length': String(pairBody.length) },
    body: pairBody
  });
  token = json<{ payload: { token: string } }>(paired).payload.token;
  const authorization = { authorization: `Bearer ${token}` };

  const catalog = await call(new URL('/catalog/snapshot', serverUrl), { headers: authorization });
  const catalogPayload = json<{
    payload: { revision: number; list: Array<{ music_id: string; file_size: number }> };
  }>(catalog).payload;
  if (catalogPayload.list.length !== 1) throw new Error('catalog fixture missing');
  const media = catalogPayload.list[0];

  const head = await call(new URL(`/media/stream/${media.music_id}`, serverUrl), {
    method: 'HEAD', headers: authorization
  });
  const range = await call(new URL(`/media/stream/${media.music_id}`, serverUrl), {
    headers: { ...authorization, range: 'bytes=65536-131071' }
  });
  if (head.status !== 200 || range.status !== 206 || range.body.length !== 65536) {
    throw new Error(`media contract failed: HEAD ${head.status}, Range ${range.status}/${range.body.length}`);
  }

  await new Promise((resolve) => setTimeout(resolve, 50));
  if (output.includes(token) || output.includes('BEGIN PRIVATE KEY')) {
    throw new Error('server output leaked a device token or private key');
  }
  console.log(`health=200 pairing=${paired.status} catalog=${catalog.status} revision=${catalogPayload.revision}`);
  console.log(`head=${head.status} range=${range.status} bytes=${range.body.length}`);
  console.log(`fingerprint=${info.fingerprint.split(':').slice(0, 6).join(':')}`);
} catch (error) {
  console.error(redact(output));
  throw error;
} finally {
  if (child && child.exitCode === null) {
    child.kill('SIGTERM');
    await new Promise<void>((resolve) => {
      const timeout = setTimeout(() => {
        if (child?.exitCode === null) child.kill('SIGKILL');
        resolve();
      }, 3000);
      child?.once('exit', () => {
        clearTimeout(timeout);
        resolve();
      });
    });
  }
  token = '';
  await rm(root, { recursive: true, force: true });
}
