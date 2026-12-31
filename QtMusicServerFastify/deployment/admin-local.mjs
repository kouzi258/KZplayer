// The browser only talks to this PC. Do not forward this listener or run it on the public host.
import { createPrivateKey } from 'node:crypto';
import { startGateway } from './admin-gateway.mjs';

const [front, back, mode] = process.argv.slice(2);
let input = '';
for await (const chunk of process.stdin) input += chunk;
const key = createPrivateKey({ key: Buffer.from(input.trim(), 'base64'), format: 'der', type: 'pkcs8' });
input = '';
startGateway(Number(front), Number(back), key, mode === 'open');
