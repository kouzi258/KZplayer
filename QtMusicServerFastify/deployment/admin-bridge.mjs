// Docker only. Forward bytes to the container loopback without publishing 9002.
// The host must run this as a user already allowed to manage this Compose project.
import { connect, createServer } from 'node:net';
import { spawn } from 'node:child_process';
import { fileURLToPath } from 'node:url';

const host = '127.0.0.1';
if (process.argv[2] === '--stdio') {
  const port = Number(process.env.QTMUSIC_ADMIN_PORT || 9002);
  const upstream = connect({ host, port });
  process.stdin.pipe(upstream).pipe(process.stdout);
  upstream.on('error', () => {
    process.exitCode = 1;
  });
  upstream.on('close', () => process.stdin.destroy());
  process.stdout.on('error', () => upstream.destroy());
} else {
  const cwd = fileURLToPath(new URL('.', import.meta.url));
  const relay = createServer((client) => {
    const child = spawn(
      'docker',
      [
        'compose',
        '--env-file',
        '.env',
        '-f',
        'compose.yaml',
        'exec',
        '-T',
        'server',
        'node',
        'deployment/admin-bridge.mjs',
        '--stdio'
      ],
      { cwd, stdio: ['pipe', 'pipe', 'inherit'], windowsHide: true }
    );
    client.pipe(child.stdin);
    child.stdout.pipe(client);
    child.on('error', (error) => {
      console.error('Cannot run Docker Compose:', error.message);
      client.destroy();
    });
    child.stdin.on('error', () => client.destroy());
    child.stdout.on('error', () => client.destroy());
    child.on('close', () => client.end());
    client.on('error', () => client.destroy());
    client.on('close', () => {
      child.stdin.end();
      if (child.exitCode === null) child.kill();
    });
    client.setTimeout(125000, () => client.destroy());
  });
  relay.maxConnections = 12;
  relay.listen(9002, host, () => console.log('QtMusic Docker relay on 127.0.0.1:9002. Ctrl+C to stop.'));
}
