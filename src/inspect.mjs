import { readdir, stat, open, realpath, mkdir, writeFile } from 'node:fs/promises';
import { createReadStream } from 'node:fs';
import { createHash } from 'node:crypto';
import path from 'node:path';

export async function classifyExecutable(executable) {
  const resolved = await realpath(executable);
  const file = await open(resolved, 'r');
  try {
    const dos = Buffer.alloc(64);
    if ((await file.read(dos, 0, 64, 0)).bytesRead !== 64 || dos.toString('ascii', 0, 2) !== 'MZ') throw new Error('Not a Windows PE executable.');
    const peOffset = dos.readUInt32LE(60);
    const size = (await file.stat()).size;
    if (peOffset < 64 || peOffset + 6 > size) throw new Error('Invalid PE header offset.');
    const pe = Buffer.alloc(6);
    await file.read(pe, 0, 6, peOffset);
    if (pe.toString('ascii', 0, 4) !== 'PE\0\0') throw new Error('Invalid PE signature.');
    const directory = path.dirname(resolved);
    const entries = await readdir(directory);
    const electron = entries.some(name => /^(chrome_.*\.pak|v8_context_snapshot\.bin|chrome_elf\.dll)$/i.test(name)) || await exists(path.join(directory, 'resources/app.asar'));
    const bootstrap = entries.some(name => /^installer\.db$/i.test(name)) && entries.some(name => /^Update\.exe$/i.test(name));
    return { path: resolved, sizeBytes: size, machine: pe.readUInt16LE(4) === 0x8664 ? 'x64' : `0x${pe.readUInt16LE(4).toString(16)}`, kind: bootstrap ? 'bootstrap' : electron ? 'electron' : 'native-candidate', verifiedPhoenix: false };
  } finally { await file.close(); }
}

async function exists(p) { try { await stat(p); return true; } catch (e) { if (e.code === 'ENOENT') return false; throw e; } }

export async function sha256(filename) {
  const hash = createHash('sha256');
  for await (const chunk of createReadStream(filename)) hash.update(chunk);
  return hash.digest('hex');
}

export async function inspectClients({ localAppData = process.env.LOCALAPPDATA, roamingAppData = process.env.APPDATA, explicitPath = '' } = {}) {
  const report = { capturedAt: new Date().toISOString(), platform: process.platform, scope: 'Discord installation directories only; no account or message data', candidates: [], scannedDirectories: 0, truncated: false, errors: [], limitation: 'PE metadata and packaging identify candidates only. Runtime GPUI/D3D11 compatibility is unverified.' };
  const seen = new Set();
  async function consider(p) {
    try {
      const resolved = await realpath(p);
      if (seen.has(resolved.toLowerCase())) return;
      seen.add(resolved.toLowerCase());
      const candidate = await classifyExecutable(resolved);
      // Hash native candidates for a future compatibility receipt; avoid hashing Electron packages.
      if (candidate.kind === 'native-candidate') candidate.sha256 = await sha256(resolved);
      report.candidates.push(candidate);
    } catch (error) { report.errors.push({ path: p, message: error.message }); }
  }
  async function walk(dir, depth) {
    if (depth < 0 || report.scannedDirectories >= 400) { report.truncated = true; return; }
    report.scannedDirectories++;
    let entries;
    try { entries = await readdir(dir, { withFileTypes: true }); }
    catch (e) { if (e.code !== 'ENOENT') report.errors.push({ path: dir, message: e.message }); return; }
    for (const entry of entries) {
      const p = path.join(dir, entry.name);
      if (entry.isFile() && /^(discord(?:canary|ptb)?|phoenix)\.exe$/i.test(entry.name)) await consider(p);
      if (entry.isDirectory() && !entry.isSymbolicLink() && !/cache|logs|indexeddb|local storage|session storage|crashpad|node_modules|packages|locales/i.test(entry.name)) await walk(p, depth - 1);
    }
  }
  if (explicitPath) await consider(explicitPath);
  for (const name of ['Discord', 'DiscordCanary', 'DiscordPTB', 'DiscordPhoenix']) if (localAppData) await walk(path.join(localAppData, name), 5);
  for (const name of ['discord', 'discordcanary', 'discordptb']) if (roamingAppData) await walk(path.join(roamingAppData, name), 4);
  return report;
}

export async function saveInspection(root, report) {
  const directory = path.join(root, '.local/reports');
  await mkdir(directory, { recursive: true });
  const filename = path.join(directory, 'client-inventory.json');
  await writeFile(filename, JSON.stringify(report, null, 2) + '\n');
  return filename;
}
