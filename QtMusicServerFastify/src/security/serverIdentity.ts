import {
  createPrivateKey,
  createPublicKey,
  randomUUID,
  X509Certificate
} from 'node:crypto';
import { access, mkdir, readFile, rename, rm, writeFile } from 'node:fs/promises';
import { dirname } from 'node:path';
import selfsigned from 'selfsigned';
import type { ServerIdentity, ServerIdentityConfig } from './securityTypes.js';

export type { ServerIdentity, ServerIdentityConfig } from './securityTypes.js';

async function exists(path: string): Promise<boolean> {
  try {
    await access(path);
    return true;
  } catch {
    return false;
  }
}

async function writeAtomic(path: string, value: string): Promise<void> {
  await mkdir(dirname(path), { recursive: true });
  const temporaryPath = `${path}.${process.pid}.${randomUUID()}.tmp`;
  try {
    await writeFile(temporaryPath, value, { encoding: 'utf8', mode: 0o600 });
    await rename(temporaryPath, path);
  } finally {
    await rm(temporaryPath, { force: true });
  }
}

function normalizedFingerprint(certificate: X509Certificate): string {
  return certificate.fingerprint256.toLowerCase();
}

function validateKeyPair(certificatePem: string, privateKeyPem: string): X509Certificate {
  const certificate = new X509Certificate(certificatePem);
  const privateKey = createPrivateKey(privateKeyPem);
  const publicFromPrivate = createPublicKey(privateKey).export({
    type: 'spki',
    format: 'der'
  });
  const publicFromCertificate = certificate.publicKey.export({
    type: 'spki',
    format: 'der'
  });
  if (!publicFromPrivate.equals(publicFromCertificate)) {
    throw new Error('TLS certificate does not match its private key');
  }
  return certificate;
}

async function loadServerId(path: string): Promise<string> {
  if (await exists(path)) {
    const serverId = (await readFile(path, 'utf8')).trim();
    if (!/^[0-9a-f]{8}-[0-9a-f]{4}-[1-5][0-9a-f]{3}-[89ab][0-9a-f]{3}-[0-9a-f]{12}$/i.test(serverId)) {
      throw new Error('Stored server ID is invalid');
    }
    return serverId;
  }
  const serverId = randomUUID();
  await writeAtomic(path, `${serverId}\n`);
  return serverId;
}

async function createCertificate(config: ServerIdentityConfig): Promise<{
  certificatePem: string;
  privateKeyPem: string;
}> {
  const notAfterDate = new Date();
  notAfterDate.setUTCFullYear(notAfterDate.getUTCFullYear() + 10);
  const generated = await selfsigned.generate(
    [{ name: 'commonName', value: 'qtmusic.local' }],
    {
      keyType: 'ec',
      curve: 'P-256',
      algorithm: 'sha256',
      notAfterDate
    }
  );
  validateKeyPair(generated.cert, generated.private);
  await writeAtomic(config.privateKeyPath, generated.private);
  try {
    await writeAtomic(config.certificatePath, generated.cert);
  } catch (error) {
    await rm(config.privateKeyPath, { force: true });
    throw error;
  }
  return {
    certificatePem: generated.cert,
    privateKeyPem: generated.private
  };
}

export async function loadOrCreateServerIdentity(
  config: ServerIdentityConfig
): Promise<ServerIdentity> {
  const certificateExists = await exists(config.certificatePath);
  const keyExists = await exists(config.privateKeyPath);
  if (certificateExists !== keyExists) {
    throw new Error('TLS certificate and private key must exist together');
  }

  const serverId = await loadServerId(config.serverIdPath);
  const material = certificateExists
    ? {
        certificatePem: await readFile(config.certificatePath, 'utf8'),
        privateKeyPem: await readFile(config.privateKeyPath, 'utf8')
      }
    : await createCertificate(config);
  const certificate = validateKeyPair(material.certificatePem, material.privateKeyPem);

  return {
    serverId,
    displayName: config.displayName,
    certificatePem: material.certificatePem,
    privateKeyPem: material.privateKeyPem,
    fingerprintSha256: normalizedFingerprint(certificate)
  };
}
