// SPDX-License-Identifier: Apache-2.0
import { readFile, realpath, lstat, stat, statfs, mkdir, writeFile, rename, rm } from 'node:fs/promises';
import { createHash, randomUUID } from 'node:crypto';
import { deflateRawSync } from 'node:zlib';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

export const root = fileURLToPath(new URL('../../', import.meta.url));
export const distribution = Object.freeze(['betterphoenix.exe', 'betterphoenix-native.exe', 'betterphoenix-update.exe', 'phoenix-themes.dll', 'LICENSE-Phoenix-Themes.txt', 'LICENSE-MinHook.txt', 'LICENSE-BetterPhoenix.txt', 'NOTICE-BetterPhoenix.txt']);
export const sha256 = bytes => createHash('sha256').update(bytes).digest('hex');
export async function version() {
  const value = JSON.parse(await readFile(path.join(root, 'package.json'), 'utf8')).version;
  if (!/^\d+\.\d+\.\d+$/.test(value)) throw new Error('The desktop release requires a stable semantic version.');
  return value;
}
function inside(owner, target) {
  const relative = path.relative(owner, target);
  return relative && !relative.startsWith('..') && !path.isAbsolute(relative);
}
export async function verifyDistribution(directory = 'build/desktop/dist') {
  const project = await realpath(root), folder = await realpath(path.resolve(project, directory));
  if (!inside(project, folder)) throw new Error('Release files must stay inside the physical project.');
  const manifestPath = path.join(folder, 'betterphoenix-update.json');
  if ((await stat(manifestPath)).size > 1048576) throw new Error('Release manifest is too large.');
  const manifestBytes = await readFile(manifestPath);
  const manifest = JSON.parse(manifestBytes);
  const current = await version(), expected = new Set(distribution), files = [];
  if (manifest.schemaVersion !== 1 || manifest.version !== current || manifest.platform !== 'windows-x64' || !Array.isArray(manifest.files) || manifest.files.length !== expected.size) throw new Error('Release manifest does not describe this desktop version.');
  let total = 0;
  for (const item of manifest.files) {
    if (!expected.delete(item.path) || item.asset !== item.path || !Number.isSafeInteger(item.bytes) || item.bytes <= 0 || item.bytes > 128 * 1024 * 1024 || !/^[a-f0-9]{64}$/.test(item.sha256)) throw new Error('Release manifest has an invalid or duplicate file.');
    const candidate = path.join(folder, item.path), attributes = await lstat(candidate), filename = await realpath(candidate);
    if (!attributes.isFile() || attributes.isSymbolicLink() || path.relative(folder, path.dirname(filename))) throw new Error('Release payload left the distribution directory.');
    if (attributes.size !== item.bytes) throw new Error('Release payload length differs: ' + item.path);
    total += item.bytes;
    if (total > 256 * 1024 * 1024) throw new Error('Release payload exceeds its total size limit.');
    const bytes = await readFile(filename);
    if (sha256(bytes) !== item.sha256) throw new Error('Release payload hash differs: ' + item.path);
    files.push({ name: item.path, bytes });
  }
  files.push({ name: 'betterphoenix-update.json', bytes: manifestBytes });
  return { version: current, directory: folder, files, manifest, total };
}
export async function outputDirectory(relative = 'build/desktop/releases') {
  const project = await realpath(root), target = path.resolve(project, relative);
  const build = await realpath(path.join(project, 'build'));
  if (!inside(project, build) || !inside(build, target)) throw new Error('Package output must stay inside the physical project build directory.');
  let current = project;
  for (const part of path.relative(project, target).split(path.sep)) {
    const next = path.join(current, part);
    await mkdir(next).catch(error => { if (error.code !== 'EEXIST') throw error; });
    const attributes = await lstat(next), physical = await realpath(next);
    if (!attributes.isDirectory() || attributes.isSymbolicLink() || !inside(project, physical)) throw new Error('Package directories cannot redirect outside the project.');
    current = physical;
  }
  return current;
}
export async function writeOwned(folder, name, bytes) {
  if (path.basename(name) !== name || name === '.' || name === '..') throw new Error('Invalid package filename.');
  const target = path.join(folder, name), existing = await lstat(target).catch(error => { if (error.code === 'ENOENT') return null; throw error; });
  if (existing && (!existing.isFile() || existing.isSymbolicLink())) throw new Error('Refusing to replace a redirected package file.');
  const temporary = path.join(folder, '.package-' + randomUUID() + '.tmp');
  try { await writeFile(temporary, bytes, { flag: 'wx' }); await rename(temporary, target); }
  finally { await rm(temporary, { force: true }); }
  return target;
}
const crcTable = Uint32Array.from({ length: 256 }, (_, value) => {
  let crc = value;
  for (let bit = 0; bit < 8; bit++) crc = (crc >>> 1) ^ ((crc & 1) ? 0xedb88320 : 0);
  return crc >>> 0;
});
function crc32(bytes) {
  let crc = 0xffffffff;
  for (const byte of bytes) crc = (crc >>> 8) ^ crcTable[(crc ^ byte) & 255];
  return (crc ^ 0xffffffff) >>> 0;
}
export function portableZip(entries) {
  if (entries.length > 65535 || new Set(entries.map(entry => entry.name)).size !== entries.length) throw new Error('Invalid ZIP entry count.');
  const local = [], central = []; let offset = 0, total = 0;
  for (const entry of entries) {
    if (!/^[A-Za-z0-9._-]+$/.test(entry.name) || entry.name === '.' || entry.name === '..') throw new Error('ZIP entries must use fixed flat filenames.');
    const name = Buffer.from(entry.name, 'utf8'), bytes = entry.bytes, compressed = deflateRawSync(bytes, { level: 9 }), crc = crc32(bytes);
    total += bytes.length;
    if (total > 256 * 1024 * 1024) throw new Error('Portable package is too large.');
    const header = Buffer.alloc(30);
    header.writeUInt32LE(0x04034b50, 0); header.writeUInt16LE(20, 4); header.writeUInt16LE(0x800, 6); header.writeUInt16LE(8, 8); header.writeUInt16LE(0x21, 12);
    header.writeUInt32LE(crc, 14); header.writeUInt32LE(compressed.length, 18); header.writeUInt32LE(bytes.length, 22); header.writeUInt16LE(name.length, 26);
    local.push(header, name, compressed);
    const directory = Buffer.alloc(46);
    directory.writeUInt32LE(0x02014b50, 0); directory.writeUInt16LE(20, 4); directory.writeUInt16LE(20, 6); directory.writeUInt16LE(0x800, 8); directory.writeUInt16LE(8, 10); directory.writeUInt16LE(0x21, 14);
    directory.writeUInt32LE(crc, 16); directory.writeUInt32LE(compressed.length, 20); directory.writeUInt32LE(bytes.length, 24); directory.writeUInt16LE(name.length, 28); directory.writeUInt32LE(offset, 42);
    central.push(directory, name); offset += header.length + name.length + compressed.length;
  }
  const directory = Buffer.concat(central), end = Buffer.alloc(22);
  end.writeUInt32LE(0x06054b50, 0); end.writeUInt16LE(entries.length, 8); end.writeUInt16LE(entries.length, 10); end.writeUInt32LE(directory.length, 12); end.writeUInt32LE(offset, 16);
  return Buffer.concat([...local, directory, end]);
}
export async function packageDesktop({ directory, output } = {}) {
  const checked = await verifyDistribution(directory), folder = await outputDirectory(output);
  const free = await statfs(folder, { bigint: true });
  if (free.bavail * free.bsize < BigInt(checked.total * 3 + 8 * 1024 * 1024)) throw new Error('Insufficient space on the physical project drive for the portable package.');
  const readme = Buffer.from('BetterPhoenix ' + checked.version + ' - portable Windows x64 desktop\r\n\r\n1. Extract the entire ZIP to a writable folder.\r\n2. Run betterphoenix.exe. No Node.js, browser or developer tools are needed.\r\n3. For plugins, open Phoenix normally. In Plugins, wait for Plugins ready and enable Oneko. If several clients are open, choose one under Client > Advanced.\r\n4. For themes, quit Discord from its tray icon. Open Client and choose Connect Phoenix. In Background, choose or paste an image. Adjust Fit or Fill and lower panel opacity. Choose Save and apply.\r\n5. In Plugins, drop a Vencord source folder or choose Add plugin... for index.ts, index.tsx or a BetterDiscord .plugin.js. Enable only trusted plugins. Keep BetterPhoenix open.\r\n6. To turn off the theme, quit Discord from the tray and choose Open Discord normally. Close BetterPhoenix to stop plugins.\r\n\r\nSettings, images, plugins and backups stay in the adjacent data folder. Keep it when updating.\r\nRemove archives a script under data/.local/removed-plugins. Undo remove restores the latest one during this session.\r\nThe app checks official updates automatically; choose Restart to update after verification.\r\nThis is an early, unsigned preview. Plugin and theme support varies by Phoenix build.\r\n\r\nSetup: https://github.com/Ludoonus/BetterPhoenix/blob/main/docs/GETTING_STARTED.md\r\nPlugins: https://github.com/Ludoonus/BetterPhoenix/blob/main/docs/LOCAL_PLUGINS.md\r\nUpdates: https://github.com/Ludoonus/BetterPhoenix/blob/main/docs/UPDATES.md\r\n', 'utf8');
  const entries = [...checked.files, { name: 'portable.flag', bytes: Buffer.from('BetterPhoenix portable workspace mode v1\n') }, { name: 'README-PORTABLE.txt', bytes: readme }];
  const archiveName = 'BetterPhoenix-windows-x64.zip', archiveBytes = portableZip(entries);
  const archive = await writeOwned(folder, archiveName, archiveBytes);
  const sums = [...checked.files, { name: archiveName, bytes: archiveBytes }].map(file => sha256(file.bytes) + '  ' + file.name).join('\n') + '\n';
  const checksums = await writeOwned(folder, 'SHA256SUMS.txt', sums);
  const receipt = { version: checked.version, platform: 'windows-x64', sourceCommit: process.env.GITHUB_SHA ?? null, archive: archiveName, bytes: archiveBytes.length, sha256: sha256(archiveBytes), files: entries.map(entry => ({ name: entry.name, bytes: entry.bytes.length, sha256: sha256(entry.bytes) })) };
  await writeOwned(folder, 'package-receipt.json', JSON.stringify(receipt, null, 2) + '\n');
  return { archive, checksums, receipt };
}
