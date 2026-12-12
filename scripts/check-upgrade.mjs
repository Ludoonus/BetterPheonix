// SPDX-License-Identifier: Apache-2.0
// Exercise a real published manager and updater. Only the candidate release
// responses are supplied locally through Manager's test transport.
import assert from 'node:assert/strict';
import { execFile, spawn } from 'node:child_process';
import { mkdir, mkdtemp, readFile, readdir, realpath, rm, stat, statfs, writeFile } from 'node:fs/promises';
import path from 'node:path';
import { setTimeout as delay } from 'node:timers/promises';
import { parseArgs, promisify } from 'node:util';
import { distribution, outputDirectory, root, sha256, verifyDistribution, writeOwned } from './lib/release.mjs';

if (process.platform !== 'win32') throw Error('The upgrade rehearsal needs a Windows desktop.');
const { values } = parseArgs({ options: {
  'test-dir': { type: 'string', default: 'build/desktop' },
  'previous-zip': { type: 'string' }
} });
const previous = '0.1.4';
const archiveSize = 1616444;
const archiveDigest = 'c495122805831d66c550bebc23528d1ca710916459779812f7b3f8bf760e8c2c';
const releases = 'https://github.com/Ludoonus/BetterPhoenix/releases';
const archiveName = 'BetterPhoenix-windows-x64.zip';
const build = await outputDirectory(values['test-dir']);
const probe = path.join(build, 'upgrade-probe.exe');
assert.equal(await realpath(probe), probe, 'Build the desktop tests first.');
const candidate = await verifyDistribution(path.join(build, 'dist'));
const base = await outputDirectory(path.join(build, 'verification'));
const space = await statfs(base);
assert.ok(space.bavail * space.bsize > candidate.total * 5 + 40 * 1024 * 1024, 'Insufficient space for upgrade test');
const work = await mkdtemp(path.join(base, 'upgrade-雪 '));
const app = path.join(work, 'BetterPhoenix');
const data = path.join(app, 'data');
const local = path.join(data, '.local');
const updates = path.join(local, 'updates');
const system = path.join(process.env.SystemRoot || 'C:\\Windows', 'System32');
const env = { ...process.env, TEMP: work, TMP: work };
const execute = promisify(execFile);
const run = (exe, args, cwd = app, timeout = 30000) =>
  execute(exe, args, { cwd, env, windowsHide: true, timeout, maxBuffer: 65536 });
const json = async file => JSON.parse(await readFile(file, 'utf8'));
const digest = async file => sha256(await readFile(file));
const write = (file, value) => writeFile(file, value, { flag: 'wx' });
const absent = async file => assert.rejects(stat(file), { code: 'ENOENT' });

async function extractPublished() {
  const zip = path.join(work, archiveName);
  if (values['previous-zip']) {
    const source = path.resolve(values['previous-zip']);
    assert.equal((await stat(source)).size, archiveSize);
    await write(zip, await readFile(source));
  } else {
    await run(path.join(system, 'curl.exe'), ['--proto', '=https', '--proto-redir', '=https', '--fail',
      '--location', '--silent', '--show-error', '--max-time', '60', '--max-filesize', String(archiveSize),
      '--output', archiveName, releases + '/download/v' + previous + '/' + archiveName], work, 65000);
  }
  assert.equal((await stat(zip)).size, archiveSize);
  assert.equal(await digest(zip), archiveDigest, 'Published archive checksum mismatch');
  const tar = path.join(system, 'tar.exe');
  // Windows tar can lose non-ASCII characters in command-line paths.
  const list = await run(tar, ['-tf', archiveName], work);
  const extras = ['betterphoenix-update.json', 'portable.flag', 'README-PORTABLE.txt'];
  assert.deepEqual(list.stdout.trim().split(/\r?\n/).sort(), [...distribution, ...extras].sort());
  await mkdir(app);
  await run(tar, ['-xf', archiveName, '-C', 'BetterPhoenix'], work);
  const manifest = await json(path.join(app, extras[0]));
  assert.equal(manifest.version, previous);
  assert.deepEqual(manifest.files.map(f => f.path).sort(), [...distribution].sort());
  for (const file of manifest.files) assert.equal(await digest(path.join(app, file.path)), file.sha256);
  await mkdir(data);
  return extras.map(name => path.join(app, name));
}

async function drivePublished(action, args) {
  const child = spawn(path.join(app, 'betterphoenix.exe'),
    ['--no-update-check', '--quit-after-ms', '45000', ...args],
    { cwd: app, env, stdio: 'ignore', windowsHide: false });
  const exit = new Promise((resolve, reject) => {
    child.once('error', reject);
    child.once('exit', resolve);
  });
  if (!child.pid) throw Error('Could not launch published manager: ' + await exit);
  try {
    await run(probe, [action, String(child.pid)]);
    const controller = new AbortController();
    try {
      const code = await Promise.race([exit, delay(15000, 'timeout', { signal: controller.signal })]);
      assert.equal(code, 0, 'Published manager failed to exit after ' + action);
    } finally { controller.abort(); }
    return child.pid;
  } finally {
    if (child.exitCode === null) await run(probe, ['close', String(child.pid)]).catch(() => {});
  }
}

async function saveProfile() {
  const image = path.join(work, 'photo with spaces.bmp');
  const bmp = Buffer.alloc(54 + 8 * 4 * 3);
  bmp.write('BM');
  for (const [offset, value] of [[2, bmp.length], [10, 54], [14, 40], [18, 8], [22, 4]])
    bmp.writeUInt32LE(value, offset);
  bmp.writeUInt16LE(1, 26);
  bmp.writeUInt16LE(24, 28);
  bmp.fill(80, 54);
  await write(image, bmp);
  await drivePublished('save', ['--page', 'appearance', '--import-image', image]);
  const themeFile = path.join(local, 'theme.json');
  const theme = await json(themeFile);
  assert.equal(theme.name, 'Upgrade rehearsal');
  assert.match(theme.wallpaper.path, /^assets\/[0-9a-f]{64}\.png$/i);
  const wallpaper = path.join(local, theme.wallpaper.path);
  assert.equal(await digest(wallpaper), path.basename(wallpaper, '.png').toLowerCase());
  const config = path.join(local, 'native/config.json');
  assert.equal((await json(config)).wallpaper_file, wallpaper);
  const preferences = path.join(updates, 'settings.json');
  assert.equal((await json(preferences)).automatic, false);

  // These formats postdate the published app. Seed them separately, including
  // a user plugin with the same ID as the incoming embedded package.
  const custom = path.join(data, 'plugins/oneko-js');
  await mkdir(custom, { recursive: true });
  const files = [
    [path.join(local, 'quick.css'), ':root { --accent: #aabbcc; }'],
    [path.join(custom, 'plugin.json'), JSON.stringify({ id: 'oneko-js', name: 'Rehearsal plugin',
      runtime: 'js', api: 1, version: '1.0.0', entry: 'index.js', capabilities: 0 })],
    [path.join(custom, 'index.js'), `module.exports = {
      start() {
        if (localStorage.getItem("upgrade-fixture") !== "preserve me") throw Error("Settings lost");
        localStorage.setItem("upgrade-readback", "recovered");
      },
      stop() {}
    };`],
    [path.join(custom, 'state.json'), '{"enabled":false}']
  ];
  for (const [file, value] of files) await write(file, value);
  return [themeFile, config, wallpaper, wallpaper + '.meta.json', path.join(local, 'native/themes/betterphoenix.theme.css'),
    ...files.map(([file]) => file)];
}

async function stageCandidate() {
  const tag = 'v' + candidate.version;
  await write(path.join(work, 'release.json'), JSON.stringify({
    tag_name: tag, html_url: releases + '/tag/' + tag, draft: false, prerelease: false,
    assets: candidate.files.map(({ name, bytes }) => ({
      name, size: bytes.length, browser_download_url: releases + '/download/' + tag + '/' + name
    }))
  }));
  await run(probe, ['stage']);
  const pending = await json(path.join(updates, 'pending.json'));
  assert.equal(pending.version, candidate.version);
  assert.equal(pending.installRoot, app);
  assert.equal(path.dirname(pending.stageDirectory), updates);
  const verify = () => run(path.join(app, 'betterphoenix-update.exe'),
    ['--verify-only', '--workspace', data, '--install-root', app]);
  const notice = 'NOTICE-BetterPhoenix.txt';
  const staged = path.join(pending.stageDirectory, notice);
  const original = await readFile(staged);
  const altered = Buffer.from(original);
  altered[0] ^= 1;
  const installed = await digest(path.join(app, notice));
  try {
    await writeFile(staged, altered);
    await assert.rejects(verify(), error => error.code === 1 && /SHA-256/.test(error.stderr));
    assert.equal(await digest(path.join(app, notice)), installed);
  } finally { await writeFile(staged, original); }
  const verified = await verify();
  assert.match(verified.stdout, /all eight files/);
  return pending;
}

async function completion(parentPid) {
  const file = path.join(updates, 'apply-last.json');
  for (let i = 0; i < 450; i++) {
    const receipt = await json(file).catch(error => {
      if (error.code !== 'ENOENT') throw error;
    });
    if (receipt) {
      assert.equal(receipt.parentPid, parentPid);
      assert.equal(receipt.installRoot, app);
      if (receipt.phase === 'complete') return receipt;
      if (!['verifying', 'preparing', 'applying', 'starting', 'installed'].includes(receipt.phase))
        throw Error(receipt.phase + ' ' + receipt.message);
    }
    await delay(100);
  }
  throw Error('The published updater did not complete within 45 seconds');
}

let success = false;
try {
  const extras = await extractPublished();
  const profile = await saveProfile();
  const preserved = new Map();
  for (const file of [...extras, ...profile]) preserved.set(file, await digest(file));
  const unrelated = 'runner-01234567-89AB-CDEF-0123-456789ABCDEF.exe';
  const sentinel = path.join(updates, unrelated);
  await write(sentinel, 'Unrelated fixture. Never execute or remove.');
  preserved.set(sentinel, await digest(sentinel));
  const pending = await stageCandidate();
  const settings = path.join(updates, 'settings.json');
  preserved.set(settings, await digest(settings));
  const parent = await drivePublished('restart', ['--page', 'updates']);
  const receipt = await completion(parent);
  const pid = receipt.guiPid;
  assert.ok(Number.isSafeInteger(pid) && pid > 0 && pid !== parent);
  try {
    assert.equal(receipt.version, candidate.version);
    assert.equal(receipt.stageDirectory, pending.stageDirectory);
    assert.equal(receipt.installedHashesVerified, true);
    assert.ok(['visible-desktop-window', 'running-child-process'].includes(receipt.startupProof));
    for (const item of candidate.manifest.files)
      assert.equal(await digest(path.join(app, item.path)), item.sha256, item.path);
    await run(probe, ['inspect', String(pid)]);
  } catch (error) {
    await run(probe, ['close', String(pid)]).catch(() => {});
    throw error;
  }
  for (const file of [path.join(updates, 'pending.json'), receipt.stageDirectory,
    receipt.backupDirectory, receipt.installTemporary]) await absent(file);
  assert.deepEqual((await readdir(updates)).filter(name => /^runner-.*\.exe$/i.test(name)), [unrelated],
    'The detached helper must retire only its own executable');
  for (const [file, hash] of preserved) assert.equal(await digest(file), hash, 'Modified ' + path.relative(app, file));
  const resources = ['plugin.json', 'assets/oneko-original.js', 'assets/oneko.gif', 'assets/oneko-LICENSE.txt'];
  for (const name of resources)
    assert.equal(await digest(path.join(local, 'bundled/oneko-js', name)), await digest(path.join(root, 'plugins/oneko-js', name)));
  const evidence = {
    from: previous, archiveDigest, to: candidate.version, transport: 'local candidate responses',
    appliedBy: 'published updater', startupProof: receipt.startupProof, inspectedVisibleWindow: true,
    installed: candidate.manifest.files.map(({ path, sha256 }) => ({ path, sha256 })),
    preserved: [...preserved.keys()].map(file => path.relative(app, file).replaceAll('\\', '/')),
    pluginDataVerified: true, pluginStartedAndDisabled: true, bundledResources: resources, rejectedTampering: true,
    cleanupVerified: true, runnerRetired: true, unrelatedFilePreserved: true
  };
  await writeOwned(await outputDirectory(path.join(build, 'releases')), 'upgrade-receipt.json',
    JSON.stringify(evidence, null, 2) + '\n');
  success = true;
  console.log('PASS published v' + previous + ' to v' + candidate.version +
    ' desktop restart, eight installed hashes, profile, wallpaper, Quick CSS, plugin data and cleanup');
} finally {
  if (success && path.dirname(work) === base && await realpath(work) === work)
    await rm(work, { recursive: true, maxRetries: 12, retryDelay: 250 });
  else console.error('Upgrade diagnostics retained in ' + work);
}
