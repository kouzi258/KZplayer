import { createServer, request } from 'node:http';
import { spawn } from 'node:child_process';
import { proof } from './admin-proof.mjs';

export function startGateway(front, back, key, openBrowser) {
  if (key.asymmetricKeyType !== 'ed25519' || front === back) throw Error('Invalid configuration');
  const host = '127.0.0.1';
  const origin = 'http://' + host + ':' + front;
  const server = createServer(async (req, res) => {
    const refuse = (code) => {
      res.writeHead(code, { 'Content-Type': 'text/plain; charset=utf-8', 'Cache-Control': 'no-store' });
      res.end(code === 502 ? '无法连接管理服务，请检查服务器或 SSH 隧道。' : '请求被拒绝');
    };
    const h = req.headers;
    if (
      req.socket.remoteAddress !== host ||
      h.host !== host + ':' + front ||
      (h.origin && h.origin !== origin) ||
      (h['sec-fetch-site'] && !['none', 'same-origin'].includes(h['sec-fetch-site'])) ||
      Object.keys(h).some((k) => k === 'forwarded' || k === 'x-real-ip' || k.startsWith('x-forwarded-')) ||
      !['GET', 'POST'].includes(req.method) ||
      (req.url !== '/' && !req.url.startsWith('/api/'))
    )
      return refuse(403);
    try {
      const chunks = [];
      let length = 0;
      for await (const chunk of req) {
        if ((length += chunk.length) > 65536) return refuse(413);
        chunks.push(chunk);
      }
      if (length && (req.method !== 'POST' || !h['content-type']?.startsWith('application/json')))
        return refuse(400);
      const body = Buffer.concat(chunks);
      const headers = proof(key, req.method, req.url, length ? JSON.parse(body.toString()) : null);
      if (h['x-qtmusic-csrf']) headers['x-qtmusic-csrf'] = h['x-qtmusic-csrf'];
      if (length) {
        headers['content-type'] = 'application/json';
        headers['content-length'] = length;
      }
      const upstream = request(
        { host, port: Number(back), agent: false, method: req.method, path: req.url, headers, timeout: 120000 },
        (reply) => {
          const allowed = [
            'content-type',
            'content-length',
            'cache-control',
            'content-security-policy',
            'x-content-type-options',
            'x-frame-options',
            'referrer-policy'
          ];
          res.writeHead(
            reply.statusCode,
            Object.fromEntries(allowed.filter((k) => k in reply.headers).map((k) => [k, reply.headers[k]]))
          );
          reply.on('error', () => res.destroy());
          reply.pipe(res);
        }
      );
      upstream.on('timeout', () => upstream.destroy());
      upstream.on('error', () => (res.headersSent ? res.destroy() : refuse(502)));
      res.on('close', () => upstream.destroy());
      upstream.end(body);
    } catch {
      refuse(400);
    }
  });
  server.listen(Number(front), host, () => {
    console.log('QtMusic Admin  ' + origin + '   Ctrl+C to stop');
    if (openBrowser)
      spawn('rundll32.exe', ['url.dll,FileProtocolHandler', origin], {
        windowsHide: true,
        stdio: 'ignore'
      }).unref();
  });
  return server;
}
