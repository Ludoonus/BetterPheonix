import test from 'node:test';
import assert from 'node:assert/strict';
import { mkdir, mkdtemp, rm, realpath, readFile, writeFile, stat } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { cloneTheme } from '../src/theme.mjs';
import { saveTheme, loadTheme, exportTheme } from '../src/storage.mjs';
import { classifyExecutable, inspectClients } from '../src/inspect.mjs';
import { createStudioServer } from '../src/server.mjs';

const root = fileURLToPath(new URL('../', import.meta.url));
const tempRoot = path.join(root, '.local/tmp');
async function workspace(t) {
  await mkdir(tempRoot, { recursive: true });
  const directory = await mkdtemp(path.join(tempRoot, 'test-'));
  t.after(async () => {
    const resolved = await realpath(directory);
    const allowed = await realpath(tempRoot);
    const relative = path.relative(allowed, resolved);
    assert.ok(relative && !relative.startsWith('..') && !path.isAbsolute(relative), 'cleanup target must remain in project test temp');
    await rm(resolved, { recursive: true, force: true });
  });
  return directory;
}

test('saving creates native runtime files, and invalid wallpaper leaves saved state intact', async t => {
  const dir = await workspace(t);
  const theme = cloneTheme(); await saveTheme(dir, theme);
  assert.deepEqual(await loadTheme(dir), theme);
  const config = JSON.parse(await readFile(path.join(dir, '.local/native/config.json'), 'utf8'));
  assert.equal(config.active_theme, 'betterpheonix.theme.css'); assert.equal(config.use_sunbird, false);
  theme.wallpaper.path = '../outside.png';
  await assert.rejects(saveTheme(dir, theme), /image picker/);
  assert.equal((await loadTheme(dir)).wallpaper.path, '');
});

test('studio uploads a local background and exports a portable native bundle', async t => {
  const dir = await workspace(t);
  const { server, origin } = await createStudioServer({ projectRoot: dir, port: 0 });
  t.after(() => new Promise(resolve => server.close(resolve)));
  const page = await (await fetch(origin)).text();
  const token = page.match(/name="betterpheonix-token" content="([a-f0-9]+)"/)[1];
  const headers = { 'X-BetterPheonix-Token': token, 'Content-Type': 'application/json' };
  const png = Buffer.from('iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVQIHWP4z8DwHwAFgAI/ScLbtAAAAABJRU5ErkJggg==', 'base64');
  const upload = await fetch(`${origin}/api/wallpaper`, { method: 'POST', headers: { 'X-BetterPheonix-Token': token }, body: png });
  assert.equal(upload.status, 201); const asset = await upload.json();
  const image = await fetch(`${origin}/wallpaper/${asset.path.split('/').pop()}`);
  assert.equal(image.headers.get('content-type'), 'image/png');
  assert.deepEqual(Buffer.from(await image.arrayBuffer()), png);
  const theme = cloneTheme(); theme.wallpaper.path = asset.path;
  const saved = await fetch(`${origin}/api/theme`, { method: 'PUT', headers, body: JSON.stringify(theme) });
  assert.equal(saved.status, 200);
  const bundle = await exportTheme(dir, theme);
  const css = await readFile(bundle.css, 'utf8');
  assert.match(css, /url\("\.\/wallpaper.png"\)/);
  assert.doesNotMatch(css, /[A-Z]:[\\/]/i);
  assert.deepEqual(await readFile(path.join(dir, 'exports/themes/wallpaper.png')), png);
  const config = JSON.parse(await readFile(path.join(dir, 'exports/config.json'), 'utf8'));
  assert.equal(config.wallpaper_file, '');
  const roundTrip = await (await fetch(`${origin}/api/state`)).json();
  assert.deepEqual(roundTrip.theme, theme);
});

test('local API refuses cross-origin writes, missing session tokens and active image formats', async t => {
  const dir = await workspace(t);
  const { server, origin } = await createStudioServer({ projectRoot: dir, port: 0 });
  t.after(() => new Promise(resolve => server.close(resolve)));
  const page = await (await fetch(origin)).text();
  const token = page.match(/name="betterpheonix-token" content="([a-f0-9]+)"/)[1];
  assert.equal((await fetch(`${origin}/api/theme`, { method: 'PUT', body: '{}' })).status, 403);
  assert.equal((await fetch(`${origin}/api/theme`, { method: 'PUT', headers: { Origin: 'https://other.example', 'X-BetterPheonix-Token': token }, body: '{}' })).status, 403);
  assert.equal((await fetch(`${origin}/api/wallpaper`, { method: 'POST', headers: { 'X-BetterPheonix-Token': token }, body: '<svg onload="alert(1)" />' })).status, 400);
  assert.equal((await fetch(`${origin}/wallpaper/outside.png`)).status, 400);
  assert.equal((await fetch(`${origin}/api/theme`, { method: 'PUT', headers: { 'X-BetterPheonix-Token': token }, body: '{bad' })).status, 400);
  assert.equal(await stat(path.join(dir, '.local/theme.json')).then(() => true, () => false), false);
});

function peFixture() {
  const bytes = Buffer.alloc(256); bytes.write('MZ'); bytes.writeUInt32LE(128, 60); bytes.write('PE\0\0', 128); bytes.writeUInt16LE(0x8664, 132); return bytes;
}

test('inventory differentiates Electron packages from unverified native candidates', async t => {
  const dir = await workspace(t); const app = path.join(dir, 'Discord/app-1');
  await mkdir(app, { recursive: true });
  await writeFile(path.join(app, 'Discord.exe'), peFixture());
  await writeFile(path.join(app, 'v8_context_snapshot.bin'), 'fixture');
  const electron = await classifyExecutable(path.join(app, 'Discord.exe'));
  assert.equal(electron.kind, 'electron');
  await rm(path.join(app, 'v8_context_snapshot.bin'));
  const candidate = await classifyExecutable(path.join(app, 'Discord.exe'));
  assert.equal(candidate.kind, 'native-candidate'); assert.equal(candidate.verifiedPhoenix, false);
  const report = await inspectClients({ localAppData: dir, roamingAppData: '', explicitPath: path.join(app, 'Discord.exe') });
  assert.equal(report.candidates.length, 1); assert.equal(report.candidates[0].machine, 'x64');
  assert.match(report.candidates[0].sha256, /^[a-f0-9]{64}$/);
  await writeFile(path.join(app, 'installer.db'), 'fixture');
  await writeFile(path.join(app, 'Update.exe'), 'fixture');
  assert.equal((await classifyExecutable(path.join(app, 'Discord.exe'))).kind, 'bootstrap');
  await writeFile(path.join(app, 'broken.exe'), Buffer.from('nope'));
  await assert.rejects(classifyExecutable(path.join(app, 'broken.exe')), /PE executable/);
});
