// A temporary registered device for the Qt integration tests. The private
// key stays in this process. The parent only receives the public key and
// the same two responses that it would get through the deployment client.
import { generateKeyPairSync } from 'node:crypto';
import { createInterface } from 'node:readline';
import { adminRequest } from '../deployment/admin.mjs';

const port = Number(process.argv[2]);
const { publicKey, privateKey } = generateKeyPairSync('ed25519');
for await (const command of createInterface({ input: process.stdin })) {
  if (command === 'register') {
    console.log(JSON.stringify({ publicKey: publicKey.export({ format: 'der', type: 'spki' }).toString('base64') }));
  } else if (command === 'pairing-code' || command === 'devices') {
    try {
      console.log(JSON.stringify(await adminRequest(command, undefined, port, privateKey)));
    } catch (error) {
      console.log(JSON.stringify({ error: error.message }));
    }
  } else {
    throw Error('Unknown test command');
  }
}
