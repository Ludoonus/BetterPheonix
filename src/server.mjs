import http from 'node:http';
import { readFile, mkdir, writeFile, stat } from 'node:fs/promises';
import path from 'node:path';
import { randomBytes, createHash, timingSafeEqual } from 'node:crypto';
import { fileURLToPath } from 'node:url';
import { CAPABILITIES, PRESETS, validateTheme } from './theme.mjs';
import { loadTheme, saveTheme, exportTheme, resolveAsset } from './storage.mjs';
import { inspectClients, saveInspection } from './inspect.mjs';
import { readNativeStatus } from './native-status.mjs';

const sourceRoot = fileURLToPath(new URL('../', import.meta.url));
const MAX_IMAGE_BYTES = 20 * 1024 * 1024;

function imageType(bytes) {
  if (bytes.length >= 24 && bytes.subarray(0, 8).equals(Buffer.from([137,80,78,71,13,10,26,10]))) return 'png';
  if (bytes.length >= 4 && bytes[0] === 255 && bytes[1] === 216 && bytes[2] === 255) return 'jpg';
  if (bytes.length >= 12 && bytes.toString('ascii', 0, 4) === 'RIFF' && bytes.toString('ascii', 8, 12) === 'WEBP') return 'webp';
  if (bytes.length >= 26 && bytes.toString('ascii', 0, 2) === 'BM') return 'bmp';
  throw new Error('Choose a PNG, JPEG, WebP, or BMP image.');
}

async function body(request, limit) {
  const parts = [];
  let size = 0;
  for await (const part of request) {
    size += part.length;
    if (size > limit) { const error = new Error(`File exceeds the ${Math.round(limit / 1024 / 1024)} MB limit.`); error.status = 413; throw error; }
    parts.push(part);
  }
  return Buffer.concat(parts);
}

export async function createStudioServer({ projectRoot = sourceRoot, port = 4317 } = {}) {
  await mkdir(path.join(projectRoot, '.local/assets'), { recursive: true });
  const token = randomBytes(24).toString('hex');
  let origin;
  const staticFiles = new Map([
    ['/', ['studio/index.html', 'text/html; charset=utf-8']],
    ['/app.mjs', ['studio/app.mjs', 'text/javascript; charset=utf-8']],
    ['/style.css', ['studio/style.css', 'text/css; charset=utf-8']],
    ['/theme.mjs', ['src/theme.mjs', 'text/javascript; charset=utf-8']],
    ['/brand.svg', ['assets/brand/mark.svg', 'image/svg+xml; charset=utf-8']],
  ]);
  const server = http.createServer(async (req, res) => {
    const reply = (status, value) => {
      res.writeHead(status, { 'Content-Type': 'application/json; charset=utf-8' });
      res.end(JSON.stringify(value));
    };
    res.setHeader('Cache-Control', 'no-store');
    res.setHeader('X-Content-Type-Options', 'nosniff');
    res.setHeader('Referrer-Policy', 'no-referrer');
    res.setHeader('Content-Security-Policy', "default-src 'self'; script-src 'self'; style-src 'self' 'unsafe-inline'; img-src 'self' blob: data:; connect-src 'self'; frame-ancestors 'none'; base-uri 'none'; form-action 'none'");
    try {
      // Restrict loopback Host/Origin too, so other sites cannot write local files.
      if (req.headers.host !== new URL(origin).host) return reply(403, { error: 'Unexpected host.' });
      if (req.headers.origin && req.headers.origin !== origin) return reply(403, { error: 'Unexpected origin.' });
      const url = new URL(req.url, origin);
      if (!['GET', 'PUT', 'POST'].includes(req.method)) return reply(405, { error: 'Method not allowed.' });
      if (req.method !== 'GET') {
        const supplied = Buffer.from(req.headers['x-betterphoenix-token'] ?? '');
        const expected = Buffer.from(token);
        if (supplied.length !== expected.length || !timingSafeEqual(supplied, expected)) return reply(403, { error: 'Refresh the editor before saving.' });
      }
      if (req.method === 'GET' && url.pathname === '/api/state') {
        const runtimeBuilt = (await Promise.all(['betterphoenix-native.exe', 'phoenix-themes.dll'].map(name => stat(path.join(projectRoot, 'build/native/dist', name)).then(() => true, () => false)))).every(Boolean);
        const runtimeObservation = await readFile(path.join(projectRoot, '.local/reports/native-runtime.json'), 'utf8').then(text => JSON.parse(text).summary, () => null);
        return reply(200, { theme: await loadTheme(projectRoot), presets: PRESETS, capabilities: CAPABILITIES, runtimeBuilt, runtimeObservation, runtimeStatus: await readNativeStatus(projectRoot) });
      }
      if (req.method === 'PUT' && url.pathname === '/api/theme') {
        const theme = validateTheme(JSON.parse((await body(req, 64 * 1024)).toString('utf8')));
        return reply(200, { theme: await saveTheme(projectRoot, theme) });
      }
      if (req.method === 'POST' && url.pathname === '/api/export') {
        const theme = validateTheme(JSON.parse((await body(req, 64 * 1024)).toString('utf8')));
        return reply(200, await exportTheme(projectRoot, theme));
      }
      if (req.method === 'POST' && url.pathname === '/api/wallpaper') {
        const bytes = await body(req, MAX_IMAGE_BYTES);
        const extension = imageType(bytes);
        const name = `${createHash('sha256').update(bytes).digest('hex')}.${extension}`;
        await writeFile(path.join(projectRoot, '.local/assets', name), bytes, { flag: 'wx' }).catch(e => { if (e.code !== 'EEXIST') throw e; });
        return reply(201, { path: `assets/${name}` });
      }
      if (req.method === 'GET' && url.pathname === '/api/inspect') {
        const report = await inspectClients();
        await saveInspection(projectRoot, report);
        return reply(200, report);
      }
      if (req.method === 'GET' && url.pathname.startsWith('/wallpaper/')) {
        const filename = await resolveAsset(projectRoot, `assets/${url.pathname.slice('/wallpaper/'.length)}`);
        const mime = { '.png': 'image/png', '.jpg': 'image/jpeg', '.webp': 'image/webp', '.bmp': 'image/bmp' }[path.extname(filename)];
        res.writeHead(200, { 'Content-Type': mime });
        return res.end(await readFile(filename));
      }
      if (req.method === 'GET' && staticFiles.has(url.pathname)) {
        const [filename, mime] = staticFiles.get(url.pathname);
        let content = await readFile(path.join(sourceRoot, filename));
        if (url.pathname === '/') content = Buffer.from(content.toString('utf8').replace('SESSION_TOKEN', token));
        res.writeHead(200, { 'Content-Type': mime });
        return res.end(content);
      }
      reply(404, { error: 'Not found.' });
    } catch (error) {
      if (!res.headersSent) reply(error.status ?? (error.code === 'ENOENT' ? 404 : 400), { error: error.message });
      else res.end();
    }
  });
  await new Promise((resolve, reject) => { server.once('error', reject); server.listen(port, '127.0.0.1', resolve); });
  origin = `http://127.0.0.1:${server.address().port}`;
  return { server, origin };
}
