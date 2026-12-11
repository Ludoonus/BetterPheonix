// SPDX-License-Identifier: Apache-2.0
import { readFile, realpath, stat } from 'node:fs/promises';
import { createHash } from 'node:crypto';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = fileURLToPath(new URL('../', import.meta.url));
const args = process.argv.slice(2);
const option = name => args[args.indexOf(name) + 1];
const tag = args.includes('--tag') ? option('--tag') : process.env.GITHUB_REF_NAME;
const version = JSON.parse(await readFile(path.join(root, 'package.json'), 'utf8')).version;
if (!/^\d+\.\d+\.\d+$/.test(version) || tag !== 'v' + version) throw new Error('Release tag must match package.json: v' + version);
if (args.includes('--dist')) {
  const directory = await realpath(path.resolve(root, option('--dist')));
  const relative = path.relative(await realpath(root), directory);
  if (!relative || relative.startsWith('..') || path.isAbsolute(relative)) throw new Error('Release files must stay inside the project.');
  const manifest = JSON.parse(await readFile(path.join(directory, 'betterphoenix-update.json'), 'utf8'));
  const expected = new Set(['betterphoenix.exe', 'betterphoenix-native.exe', 'betterphoenix-update.exe', 'phoenix-themes.dll', 'LICENSE-Phoenix-Themes.txt', 'LICENSE-MinHook.txt', 'LICENSE-BetterPhoenix.txt', 'NOTICE-BetterPhoenix.txt']);
  if (manifest.schemaVersion !== 1 || manifest.version !== version || manifest.platform !== 'windows-x64' || !Array.isArray(manifest.files) || manifest.files.length !== expected.size) throw new Error('Release manifest does not describe this desktop version.');
  for (const file of manifest.files) {
    if (!expected.delete(file.path) || file.asset !== file.path || !Number.isSafeInteger(file.bytes) || file.bytes <= 0 || !/^[a-f0-9]{64}$/.test(file.sha256)) throw new Error('Release manifest has an invalid or duplicate file.');
    const filename = await realpath(path.join(directory, file.path));
    if (path.dirname(filename).toLowerCase() !== directory.toLowerCase() || !(await stat(filename)).isFile()) throw new Error('Release payload left the distribution directory.');
    const bytes = await readFile(filename);
    if (bytes.length !== file.bytes || createHash('sha256').update(bytes).digest('hex') !== file.sha256) throw new Error('Release payload does not match its recorded hash: ' + file.path);
  }
  console.log('Verified all eight update assets and manifest for ' + tag + '.');
} else console.log('Verified release version ' + tag + '.');
