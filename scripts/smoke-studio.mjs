/** Optional real-browser smoke test using installed Chrome and its local DevTools protocol. */
import { spawn } from 'node:child_process';
import { mkdir, mkdtemp, readFile, writeFile, realpath, rm, stat, statfs } from 'node:fs/promises';
import path from 'node:path';
import assert from 'node:assert/strict';
import { fileURLToPath } from 'node:url';
import { createStudioServer } from '../src/server.mjs';

const root = fileURLToPath(new URL('../', import.meta.url));
const tempBase = path.join(root, '.local/tmp');
await mkdir(tempBase, { recursive: true });
const disk = await statfs(await realpath(tempBase));
if (Number(disk.bavail) * Number(disk.bsize) < 512 * 1024 * 1024) throw new Error('Browser verification needs 512 MB free on the project drive.');
const chrome = process.env.BETTERPHOENIX_CHROME ?? 'C:/Program Files/Google/Chrome/Application/chrome.exe';
await stat(chrome).catch(() => { throw new Error('Set BETTERPHOENIX_CHROME to an existing Chrome executable. No browser will be downloaded.'); });
const temp = await mkdtemp(path.join(tempBase, 'browser-'));
const reportDir = path.join(root, '.local/reports');
await mkdir(reportDir, { recursive: true });
const { server, origin } = await createStudioServer({ projectRoot: temp, port: 0 });
const browser = spawn(chrome, ['--headless=new', '--disable-gpu', '--no-first-run', '--no-default-browser-check', '--disable-background-networking', '--disable-component-update', '--disable-sync', '--disable-extensions', `--user-data-dir=${path.join(temp, 'profile')}`, '--remote-debugging-address=127.0.0.1', '--remote-debugging-port=0', '--window-size=1440,1080', origin], { windowsHide: true, stdio: ['ignore', 'ignore', 'pipe'], env: { ...process.env, TEMP: temp, TMP: temp } });
let browserError;
browser.on('error', error => { browserError = error; });
let stderr = '';
browser.stderr.on('data', chunk => { stderr = (stderr + chunk.toString()).slice(-16000); });
let ws;
let browserWs;
const delay = ms => new Promise(resolve => setTimeout(resolve, ms));
async function until(fn, description, timeout = 10000) {
  const end = Date.now() + timeout;
  while (Date.now() < end) { if (browserError) throw browserError; const result = await fn(); if (result) return result; await delay(75); }
  throw new Error(`Timed out: ${description}`);
}
async function connection(url) {
  const socket = new WebSocket(url);
  await new Promise((resolve, reject) => { socket.addEventListener('open', resolve, { once: true }); socket.addEventListener('error', reject, { once: true }); });
  let nextId = 0;
  const pending = new Map();
  const errors = [];
  socket.addEventListener('message', event => {
    const result = JSON.parse(event.data);
    if (result.method === 'Runtime.exceptionThrown') errors.push(result.params.exceptionDetails.text);
    if (result.id && pending.has(result.id)) {
      const entry = pending.get(result.id); clearTimeout(entry.timer); pending.delete(result.id);
      if (result.error) entry.reject(new Error(result.error.message)); else entry.resolve(result.result);
    }
  });
  return { socket, errors, call: (method, params = {}) => new Promise((resolve, reject) => {
    const id = ++nextId;
    const timer = setTimeout(() => { pending.delete(id); reject(new Error(`DevTools timeout: ${method}`)); }, 10000);
    pending.set(id, { resolve, reject, timer }); socket.send(JSON.stringify({ id, method, params }));
  }) };
}
try {
  const portText = await until(() => readFile(path.join(temp, 'profile/DevToolsActivePort'), 'utf8').catch(() => ''), 'headless browser startup');
  const [port, browserPath] = portText.trim().split(/\r?\n/);
  browserWs = await connection(`ws://127.0.0.1:${port}${browserPath}`);
  const target = await until(async () => (await (await fetch(`http://127.0.0.1:${port}/json/list`)).json()).find(item => item.type === 'page' && item.url.startsWith(origin)), 'studio tab');
  ws = await connection(target.webSocketDebuggerUrl);
  await ws.call('Runtime.enable'); await ws.call('Page.enable');
  async function evaluate(expression) {
    const result = await ws.call('Runtime.evaluate', { expression, awaitPromise: true, returnByValue: true });
    if (result.exceptionDetails) throw new Error(result.exceptionDetails.exception?.description ?? result.exceptionDetails.text);
    return result.result.value;
  }
  await until(() => evaluate("document.getElementById('status')?.textContent?.startsWith('Ready')"), 'studio initialization');
  await evaluate("document.getElementById('preset-midnight').click()");
  assert.equal(await evaluate("document.getElementById('preview').style.getPropertyValue('--accent')"), '#9bafff');
  await evaluate("document.getElementById('opacity').value='0.6';document.getElementById('opacity').dispatchEvent(new Event('input',{bubbles:true}))");
  const png = 'iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVQIHWP4z8DwHwAFgAI/ScLbtAAAAABJRU5ErkJggg==';
  await evaluate(`(() => { const bytes=Uint8Array.from(atob('${png}'),c=>c.charCodeAt(0)); const dt=new DataTransfer(); dt.items.add(new File([bytes],'test.png',{type:'image/png'})); const input=document.getElementById('wallpaper'); input.files=dt.files; input.dispatchEvent(new Event('change',{bubbles:true})); })()`);
  await until(() => evaluate("document.getElementById('wallpaper-layer').style.backgroundImage.includes('/wallpaper/')"), 'wallpaper picker');
  await evaluate("document.getElementById('save').click()");
  await until(() => evaluate("document.getElementById('status').textContent.startsWith('Saved locally')"), 'theme save');
  const saved = JSON.parse(await readFile(path.join(temp, '.local/theme.json'), 'utf8'));
  assert.equal(saved.name, 'Midnight'); assert.equal(saved.wallpaper.opacity, 0.6); assert.match(saved.wallpaper.path, /^assets\//);
  await evaluate("document.getElementById('export-native').click()");
  await until(() => evaluate("document.getElementById('status').textContent.startsWith('Native bundle written')"), 'native theme export');
  assert.match(await readFile(path.join(temp, 'exports/themes/betterphoenix.theme.css'), 'utf8'), /--background-opacity: 0.6;/);
  await evaluate("document.getElementById('reset').click()");
  // Capture both layouts after testing controls. The actual user's saved theme remains unchanged.
  for (const [name, width, height] of [['desktop', 1440, 1080], ['mobile', 390, 844]]) {
    await ws.call('Emulation.setDeviceMetricsOverride', { width, height, deviceScaleFactor: 1, mobile: false });
    await delay(150);
    const metrics = await evaluate('({scroll:document.documentElement.scrollWidth, width:innerWidth})');
    assert.ok(metrics.scroll <= metrics.width + 1, `${name} layout must not overflow horizontally`);
    const layout = await ws.call('Page.getLayoutMetrics');
    const screenshot = await ws.call('Page.captureScreenshot', { format: 'png', captureBeyondViewport: true, clip: { x: 0, y: 0, width: layout.cssContentSize.width, height: layout.cssContentSize.height, scale: 1 } });
    await writeFile(path.join(reportDir, `studio-${name}.png`), Buffer.from(screenshot.data, 'base64'));
  }
  assert.deepEqual(ws.errors, []);
  await writeFile(path.join(reportDir, 'browser-smoke.json'), JSON.stringify({ passed: true, checkedAt: new Date().toISOString(), checks: ['page initialization', 'preset colors', 'background selection', 'opacity control', 'save round trip', 'portable export', 'desktop/mobile overflow', 'uncaught runtime exceptions'], screenshots: ['studio-desktop.png', 'studio-mobile.png'] }, null, 2) + '\n');
  console.log('Browser smoke passed: presets, wallpaper, opacity, save/export, desktop/mobile layouts; no uncaught runtime exceptions.');
} finally {
  if (browserWs) await browserWs.call('Browser.close').catch(() => {});
  ws?.socket.close(); browserWs?.socket.close();
  if (browser.exitCode === null) {
    await Promise.race([new Promise(resolve => browser.once('exit', resolve)), delay(5000)]);
    if (browser.exitCode === null) browser.kill();
  }
  await new Promise(resolve => server.close(resolve));
  await writeFile(path.join(reportDir, 'browser-stderr.log'), stderr);
  const resolved = await realpath(temp); const allowed = await realpath(tempBase);
  const relative = path.relative(allowed, resolved);
  if (!relative || relative.startsWith('..') || path.isAbsolute(relative)) throw new Error('Refusing browser cleanup outside project temp.');
  await rm(resolved, { recursive: true, force: true, maxRetries: 5, retryDelay: 200 });
}
