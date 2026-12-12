// SPDX-License-Identifier: Apache-2.0
import { readFile, realpath, lstat, mkdtemp, rm, statfs, writeFile } from 'node:fs/promises';
import { execFile } from 'node:child_process';
import { promisify } from 'node:util';
import path from 'node:path';
import { root, distribution, outputDirectory, sha256, verifyDistribution } from './lib/release.mjs';
const execute = promisify(execFile);
if (process.platform !== 'win32') throw new Error('Portable first-launch checks require Windows.');
const args = process.argv.slice(2);
function option(name, fallback) {
  const at = args.indexOf(name);
  if (at < 0) return fallback;
  if (!args[at + 1] || args[at + 1].startsWith('--')) throw new Error(name + ' requires a value.');
  return args[at + 1];
}
const project = await realpath(root);
const archive = await realpath(path.resolve(project, option('--archive', 'build/desktop/releases/BetterPhoenix-windows-x64.zip')));
const relativeArchive = path.relative(project, archive);
if (!relativeArchive || relativeArchive.startsWith('..') || path.isAbsolute(relativeArchive)) throw new Error('Portable checks must read a project-owned archive.');
const receipt = JSON.parse(await readFile(path.resolve(project, option('--receipt', 'build/desktop/releases/package-receipt.json')), 'utf8'));
const bytes = await readFile(archive);
if (bytes.length !== receipt.bytes || sha256(bytes) !== receipt.sha256) throw new Error('Portable ZIP differs from its package receipt.');
const expected = new Set([...distribution, 'betterphoenix-update.json', 'portable.flag', 'README-PORTABLE.txt']);
if (!Array.isArray(receipt.files) || receipt.files.length !== expected.size || new Set(receipt.files.map(file => file.name)).size !== expected.size || receipt.files.some(file => !expected.has(file.name))) throw new Error('Portable receipt has an invalid file list.');
const base = await outputDirectory('build/desktop/verification');
const free = await statfs(base, { bigint: true });
const required = receipt.files.reduce((sum, file) => sum + file.bytes, bytes.length) + 8 * 1024 * 1024;
if (!Number.isSafeInteger(required) || required > 264 * 1024 * 1024 || free.bavail * free.bsize < BigInt(required)) throw new Error('Insufficient project-drive space for portable verification.');
const temporary = await mkdtemp(path.join(base, 'portable-雪 '));
const tar = path.join(process.env.SystemRoot || 'C:\\Windows', 'System32', 'tar.exe');
const environment = { ...process.env, TEMP: temporary, TMP: temporary };
let passed = false;
try {
  // Avoid lossy command-line paths in Windows tar and extract exactly the bytes checked above.
  const copy = path.join(temporary, 'verified.zip');
  await writeFile(copy, bytes, { flag: 'wx' });
  const listed = await execute(tar, ['-tf', 'verified.zip'], { cwd: temporary, env: environment, windowsHide: true, timeout: 15000, maxBuffer: 65536 });
  const names = listed.stdout.trim().split(/\r?\n/);
  if (names.length !== expected.size || new Set(names).size !== expected.size || names.some(name => !expected.has(name))) throw new Error('Portable ZIP entries differ from the fixed flat package.');
  await execute(tar, ['-xf', 'verified.zip'], { cwd: temporary, env: environment, windowsHide: true, timeout: 15000, maxBuffer: 65536 });
  await rm(copy);
  for (const file of receipt.files) {
    const filename = path.join(temporary, file.name), attributes = await lstat(filename), physical = await realpath(filename);
    if (!attributes.isFile() || attributes.isSymbolicLink() || path.dirname(physical) !== await realpath(temporary)) throw new Error('Portable payload escaped its extracted directory.');
    const content = await readFile(filename);
    if (content.length !== file.bytes || sha256(content) !== file.sha256) throw new Error('Extracted payload hash differs: ' + file.name);
  }
  await verifyDistribution(temporary);
  const originalPath = path.join(project, '.local', 'theme.json');
  const original = await readFile(originalPath).catch(error => { if (error.code === 'ENOENT') return null; throw error; });
  if (args.includes('--live-plugins')) {
    const probe = path.resolve(project, option('--test-dir', 'build/desktop'), 'desktop-ui-tests.exe');
    if (await realpath(probe) !== probe || !probe.startsWith(path.join(project, 'build') + path.sep))
      throw Error('Expected an unlinked desktop UI probe in the project build directory.');
    const live = await execute(probe, [path.join(temporary, 'betterphoenix.exe'), '--live-plugins'],
      { cwd: temporary, env: environment, windowsHide: true, timeout: 45000, maxBuffer: 65536 });
    if (!live.stdout.includes('PASS live Phoenix automatic plugin window Oneko bounds click-through rescan manual selection restart cleanup'))
      throw Error('Incomplete live plugin window checks.');
    console.log(live.stdout.trim());
  }
  await execute(path.join(temporary, 'betterphoenix.exe'), ['--no-update-check', '--no-plugin-windows', '--quit-after-ms', '1000'], { cwd: base, env: environment, windowsHide: false, timeout: 15000, maxBuffer: 65536 });
  const data = path.join(temporary, 'data'), dataAttributes = await lstat(data), physicalData = await realpath(data);
  if (!dataAttributes.isDirectory() || dataAttributes.isSymbolicLink() || path.dirname(physicalData) !== await realpath(temporary)) throw new Error('First launch did not create adjacent portable data.');
  for (const file of ['plugin.json', 'assets/oneko-original.js', 'assets/oneko.gif', 'assets/oneko-LICENSE.txt']) {
    const bundled = await readFile(path.join(data, '.local', 'bundled', 'oneko-js', file));
    const source = await readFile(path.join(project, 'plugins', 'oneko-js', file));
    if (!bundled.equals(source)) throw new Error('Packaged Oneko differs from source: ' + file);
  }
  const install = source => execute(path.join(temporary, 'betterphoenix.exe'),
    ['--install-plugin', source, '--no-update-check', '--no-plugin-windows', '--quit-after-ms', '1100'],
    { cwd: base, env: { ...environment, NODE_PATH: '', PATH: path.dirname(tar) }, windowsHide: true, timeout: 15000 });
  await install(path.join(project, 'plugins', 'spotify-controls-js', 'upstream'));
  const player = path.join(data, 'plugins', 'vc-SpotifyControls.vencord.js');
  const imported = await readFile(player, 'utf8');
  const fixtures = path.join(project, 'tests', 'fixtures', 'flux');
  await install(path.join(fixtures, 'vencord'));
  await install(path.join(fixtures, 'betterdiscord'));
  const observer = path.join(data, 'plugins', 'vc-FluxObserver.vencord.js');
  const listener = path.join(data, 'plugins', 'betterdiscord', 'index.js');
  const access = text => text.split('*/', 1)[0].match(/^ \* @media (\w+)$/m)?.[1];
  if (access(imported) !== 'playback' || access(await readFile(observer, 'utf8')) !== 'read')
    throw Error('The importer must distinguish media events from playback controls.');
  for (const file of ['plugin.json', 'index.js']) {
    const original = await readFile(path.join(fixtures, 'betterdiscord', file));
    if (!(await readFile(path.join(path.dirname(listener), file))).equals(original))
      throw Error('The portable importer changed the BetterDiscord event fixture.');
  }
  if (args.includes('--live-media')) {
    // The interactive Windows test uses only a muted player owned by this
    // process. The executable is a build artifact outside the release ZIP.
    const probe = path.resolve(project, option('--test-dir', 'build/desktop'), 'music-tests.exe');
    if (await realpath(probe) !== probe || !probe.startsWith(path.join(project, 'build') + path.sep))
      throw Error('Expected an unlinked Windows media probe in the project build directory.');
    const live = await execute(probe, ['--live', player, observer, listener],
      { cwd: temporary, env: environment, windowsHide: true, timeout: 45000, maxBuffer: 65536 });
    if (!live.stdout.includes('PASS Flux live Windows play pause retirement denied-control both formats') ||
        !live.stdout.includes('PASS original cover filter brightness hover and restoration') ||
        !live.stdout.includes('PASS music-live original-component owned-silent-session'))
      throw Error('Incomplete live media and listener results.');
    console.log(live.stdout.trim());
  }
  const sharedHost = (await readFile(path.join(project, 'scripts/vencord-tools/host.min.js'), 'utf8')).replaceAll("\r\n", "\n");
  if (!imported.includes('@betterphoenix-host 1') || imported.includes(sharedHost))
    throw Error('The portable importer must use the shared app runtime.');
  if (!imported.includes('@source Vencord') || !imported.includes('vc-spotify-player') ||
      !imported.includes('PlayerComponent.tsx')) throw Error('Portable source import failed.');
  const notice = await readFile(path.join(temporary, 'NOTICE-BetterPhoenix.txt'), 'utf8');
  for (const license of ['vendor/quickjs-ng/LICENSE', 'plugins/oneko-js/assets/oneko-LICENSE.txt', 'scripts/vencord-tools/NOTICE.txt']) {
    if (!notice.includes(await readFile(path.join(project, license), 'utf8'))) throw new Error('Missing license: ' + license);
  }
  const after = await readFile(originalPath).catch(error => { if (error.code === 'ENOENT') return null; throw error; });
  if ((original === null) !== (after === null) || (original && !original.equals(after))) throw new Error('Portable first launch changed checkout appearance settings.');
  passed = true;
  console.log('PASS: portable ZIP extracted by Windows tar, all eleven files verified, Oneko and dependency notices verified, standalone EXE created adjacent data, imported original TSX offline, verified read-only event fixtures and preserved checkout settings.');
} finally {
  if (passed) {
    const physical = await realpath(temporary);
    if (path.dirname(physical) !== await realpath(base) || !path.basename(physical).startsWith('portable-')) throw new Error('Refusing verification cleanup outside its owned directory.');
    await rm(physical, { recursive: true, force: false });
  } else console.error('Portable verification evidence retained at ' + temporary);
}
