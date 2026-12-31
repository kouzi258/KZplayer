import { proof } from './admin-proof.mjs';
import { readFile } from 'node:fs/promises';
import { X509Certificate } from 'node:crypto';
import { pathToFileURL } from 'node:url';

export async function adminRequest(command, deviceId, port = 19002, testKey) {
  const base = `http://127.0.0.1:${port}`;
  const request = async (path, options = {}) => {
    if (testKey) options.headers = { ...options.headers, ...proof(testKey, options.method || 'GET', path) };
    const response = await fetch(base + path, { ...options, signal: AbortSignal.timeout(5000) });
    if (!response.ok) throw new Error(`Admin request failed: HTTP ${response.status}`);
    return response;
  };
  if (command === 'devices') return (await (await request('/api/devices')).json()).payload;
  if (!['bootstrap-code', 'pairing-code', 'revoke'].includes(command)) {
    throw new Error('Use bootstrap-code, pairing-code, devices, revoke DEVICE_ID or identity');
  }
  if (command === 'revoke' && !deviceId) throw new Error('A device ID is required');
  // Reuse the private admin page's CSRF contract; never expose a second admin listener.
  const page = await (await request('/')).text();
  const token = /const csrf=("[A-Za-z0-9_-]+");/.exec(page);
  if (!token) throw new Error('Admin page CSRF contract changed');
  const path =
    command === 'bootstrap-code'
      ? '/api/bootstrap-code'
      : command === 'pairing-code'
        ? '/api/pairing-code'
        : `/api/devices/${encodeURIComponent(deviceId)}/revoke`;
  return (
    await (
      await request(path, { method: 'POST', headers: { 'x-qtmusic-csrf': JSON.parse(token[1]) } })
    ).json()
  ).payload;
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
  try {
    const [command, deviceId] = process.argv.slice(2);
    const data = process.env.QTMUSIC_DATA_DIR || '/app/data';
    const result =
      command === 'identity'
        ? {
            serverId: (await readFile(`${data}/server-id`, 'utf8')).trim(),
            fingerprint: new X509Certificate(await readFile(`${data}/tls/server-cert.pem`)).fingerprint256
          }
        : await adminRequest(command, deviceId, Number(process.env.QTMUSIC_LOCAL_ADMIN_PORT || 19002));
    console.log(JSON.stringify(result, null, 2));
  } catch (error) {
    console.error(error.message);
    process.exitCode = 1;
  }
}
