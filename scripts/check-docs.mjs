import { readdir, readFile, stat } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = fileURLToPath(new URL('../', import.meta.url));
const files = ['README.md', 'CONTRIBUTING.md', 'CHANGELOG.md', 'THIRD_PARTY_NOTICES.md'];
async function collect(directory) {
  for (const entry of await readdir(path.join(root, directory), { withFileTypes: true })) {
    if (entry.isSymbolicLink()) continue;
    const name = path.join(directory, entry.name);
    if (entry.isDirectory()) await collect(name);
    else if (name.endsWith('.md')) files.push(name);
  }
}
await collect('docs');
let checked = 0;
const failures = [];
for (const file of files) {
  const content = await readFile(path.join(root, file), 'utf8');
  const links = [...content.matchAll(/\[[^\]]*\]\(([^\s)]+)\)/g), ...content.matchAll(/(?:src|srcset)="([^"]+)"/g)];
  for (const match of links) {
    const target = match[1];
    if (/^(?:https?:|mailto:|data:|#)/i.test(target)) continue;
    const filename = decodeURIComponent(target.split('#')[0]);
    if (!filename) continue;
    const resolved = path.resolve(root, path.dirname(file), filename);
    const relative = path.relative(root, resolved);
    checked++;
    if (relative.startsWith('..') || path.isAbsolute(relative)) failures.push(`${file}: link leaves the repository: ${target}`);
    else if (!(await stat(resolved).catch(() => null))) failures.push(`${file}: missing ${target}`);
  }
}
const backlog = JSON.parse(await readFile(path.join(root, 'docs/feature-backlog.json'), 'utf8'));
const entries = [...backlog.pluginInventory, ...backlog.corePluginInventory, ...backlog.internalApiInventory];
if (new Set(entries.map(entry => entry.id)).size !== entries.length) failures.push('Duplicate feature inventory IDs.');
for (const [key, expected] of [['pluginInventory', backlog.counts.vencordTopLevelPlugins], ['corePluginInventory', backlog.counts.vencordCorePlugins], ['internalApiInventory', backlog.counts.vencordInternalApiDependencies]]) {
  if (backlog[key].length !== expected) failures.push(`Inventory count mismatch: ${key}`);
}
if (failures.length) {
  console.error(failures.join('\n'));
  process.exitCode = 1;
} else console.log(`Checked ${checked} local documentation links and ${entries.length} reference inventory entries.`);
