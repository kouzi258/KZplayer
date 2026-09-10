import { readFile } from 'node:fs/promises';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { spawnSync } from 'node:child_process';
import { probe } from './healthcheck.mjs';

const deploymentDir = dirname(fileURLToPath(import.meta.url));
const compose = (...args) => {
  const result = spawnSync('docker', ['compose', '-f', 'compose.yaml', ...args], {
    cwd: deploymentDir,
    encoding: 'utf8'
  });
  if (result.status !== 0) {
    throw new Error(result.stderr || result.stdout || `docker compose ${args.join(' ')} failed`);
  }
  return result.stdout;
};

async function waitFor(status, attempts = 20) {
  let lastError;
  for (let attempt = 0; attempt < attempts; attempt += 1) {
    try {
      return await probe(Number(process.env.SERVER_PORT || 9001), status);
    } catch (error) {
      lastError = error;
      await new Promise((resolve) => setTimeout(resolve, 1000));
    }
  }
  throw lastError;
}

function assertLogsRedacted(logs, envText) {
  const secrets = envText.split(/\r?\n/)
    .map((line) => line.match(/^(?:MYSQL_PASSWORD|MYSQL_ROOT_PASSWORD)=(.+)$/)?.[1])
    .filter(Boolean);
  for (const secret of secrets) {
    if (logs.includes(secret)) throw new Error('Container logs contain a database secret');
  }
  if (/authorization[^\n]*bearer\s+\S+/i.test(logs)
      || /"bootstrapCode"\s*:/i.test(logs)) {
    throw new Error('Container logs contain an account or bootstrap credential');
  }
}

await waitFor('ready');
compose('pause', 'mysql');
try {
  const degraded = await waitFor('degraded');
  if (degraded.dependencies?.catalog !== 'ready') {
    throw new Error('Catalog did not remain readable while MySQL was paused');
  }
} finally {
  compose('unpause', 'mysql');
}
await waitFor('ready', 30);
const logs = compose('logs', '--no-color', 'server');
const envText = await readFile(join(deploymentDir, '.env'), 'utf8');
assertLogsRedacted(logs, envText);
console.log('MySQL interruption, recovery, catalog availability, and log redaction passed.');
