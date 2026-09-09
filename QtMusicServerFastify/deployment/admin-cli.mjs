import { stdin, stdout } from 'node:process';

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

async function main() {
  const args = options(process.argv.slice(2));
  if (args.command !== 'bootstrap-owner') {
    throw new Error('Usage: node deployment/admin-cli.mjs bootstrap-owner --server URL --code CODE --username NAME [--display-name NAME]');
  }
  for (const required of ['server', 'code', 'username']) {
    if (!args[required]) throw new Error(`Missing --${required}`);
  }
  const password = await readPassword();
  const response = await fetch(new URL('/v1/bootstrap/owner', args.server), {
    method: 'POST',
    headers: { 'content-type': 'application/json' },
    body: JSON.stringify({
      code: args.code,
      username: args.username,
      displayName: args['display-name'],
      password
    }),
    signal: AbortSignal.timeout(10_000)
  });
  const body = await response.json();
  if (!response.ok) throw new Error(body.message ?? `HTTP ${response.status}`);
  stdout.write(`${JSON.stringify(body.payload, null, 2)}\n`);
}

main().catch((error) => {
  console.error(error instanceof Error ? error.message : String(error));
  process.exitCode = 1;
});
