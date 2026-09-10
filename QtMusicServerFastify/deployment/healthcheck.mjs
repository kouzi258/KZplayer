import https from 'node:https';
import { pathToFileURL } from 'node:url';

export function probe(port = 9001, expectedStatus = 'ready') {
  return new Promise((resolve, reject) => {
    // Only this container-local self-signed certificate probe skips CA validation.
    const request = https.get({ hostname: '127.0.0.1', port, path: '/health',
      rejectUnauthorized: false, timeout: 5000 }, (response) => {
      let body = '';
      response.on('data', (chunk) => {
        body += chunk;
        if (body.length > 4096) request.destroy(new Error('Health response too large'));
      });
      response.on('error', reject);
      response.on('end', () => {
        try {
          const result = JSON.parse(body);
          if (response.statusCode !== 200 || result.code !== 0
              || result.payload?.status !== expectedStatus) {
            throw new Error('Server health check failed');
          }
          resolve(result.payload);
        } catch (error) { reject(error); }
      });
    });
    request.on('timeout', () => request.destroy(new Error('Health check timed out')));
    request.on('error', reject);
  });
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
  probe(Number(process.env.QTMUSIC_SERVER_PORT || 9001), process.argv[2] || 'ready')
    .catch((error) => { console.error(error.message); process.exitCode = 1; });
}
