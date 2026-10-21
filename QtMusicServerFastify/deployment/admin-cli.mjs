import { stdin, stdout } from 'node:process';
import https from 'node:https';
import { readFile } from 'node:fs/promises';

function options(argv) {
  const result = { command: argv[0] ?? '' };
  for (let index = 1; index < argv.length; index += 1) {
    const key = argv[index];
    if (!key.startsWith('--')) throw new Error(`Unexpected argument: ${key}`);
    if (key === '--password') throw new Error('Pass the password through the hidden prompt or stdin');
    const value = argv[index + 1];
    if (!value || value.startsWith('--')) throw new Error(`Missing value for ${key}`);
    result[key.slice(2)] = value;
    index += 1;
  }
  return result;
}

async function readPassword() {
  if (!stdin.isTTY) {
    let value = '';
    for await (const chunk of stdin) value += chunk;
    return value.replace(/[\r\n]+$/, '');
  }
  stdout.write('Owner password: ');
  stdin.setRawMode(true);
  stdin.resume();
  return new Promise((resolve, reject) => {
    let value = '';
    const finish = () => {
      stdin.setRawMode(false);
      stdin.pause();
      stdout.write('\n');
      resolve(value);
    };
    stdin.on('data', function onData(chunk) {
      for (const byte of chunk) {
        if (byte === 3) {
          stdin.off('data', onData);
          stdin.setRawMode(false);
          reject(new Error('Cancelled'));
          return;
        }
        if (byte === 13 || byte === 10) {
          stdin.off('data', onData);
          finish();
          return;
        }
        if (byte === 8 || byte === 127) value = value.slice(0, -1);
        else value += Buffer.from([byte]).toString('utf8');
      }
    });
  });
}

async function createOwner(server, payload) {
  const dataDir = process.env.QTMUSIC_DATA_DIR || '/app/data';
  const certificatePath = process.env.QTMUSIC_TLS_CERT_PATH || `${dataDir}/tls/server-cert.pem`;
  const ca = await readFile(certificatePath, 'utf8');
  const target = new URL('/v1/bootstrap/owner', server);
  if (target.protocol !== 'https:' || !['127.0.0.1', 'localhost', '::1'].includes(target.hostname)) {
    throw new Error('bootstrap-owner must connect to the container-local HTTPS endpoint');
  }
  return new Promise((resolve, reject) => {
    const request = https.request(target, {
      method: 'POST',
      ca,
      checkServerIdentity: () => undefined,
      headers: { 'content-type': 'application/json' },
      timeout: 10_000
    }, (response) => {
      let text = '';
      response.setEncoding('utf8');
      response.on('data', (chunk) => { text += chunk; });
      response.on('end', () => {
        try {
          const body = JSON.parse(text);
          if ((response.statusCode ?? 500) >= 400) {
            reject(new Error(body.message ?? `HTTP ${response.statusCode}`));
          } else {
            resolve(body);
          }
        } catch (error) {
          reject(error);
        }
      });
    });
    request.on('timeout', () => request.destroy(new Error('Bootstrap request timed out')));
    request.on('error', reject);
    request.end(JSON.stringify(payload));
  });
}

async function main() {
  const args = options(process.argv.slice(2));
  if (args.command !== 'bootstrap-owner') {
    throw new Error('Usage: node deployment/admin-cli.mjs bootstrap-owner --server URL --code CODE --username NAME [--display-name NAME]');
  }
  for (const required of ['server', 'code', 'username']) {
    if (!args[required]) throw new Error(`Missing --${required}`);
  }
  const password = await readPassword();
  const body = await createOwner(args.server, {
    code: args.code,
    username: args.username,
    displayName: args['display-name'],
    password
  });
  stdout.write(`${JSON.stringify(body.payload, null, 2)}\n`);
}

main().catch((error) => {
  console.error(error instanceof Error ? error.message : String(error));
  process.exitCode = 1;
});
