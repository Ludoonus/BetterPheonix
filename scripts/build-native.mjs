#!/usr/bin/env node
/** Build the pinned Windows adapter with installed MSVC/SDK tools only. */
import { embedVencordTools } from './vencord-tools/embed.mjs';
import { createHash, randomUUID } from 'node:crypto';
import { spawn } from 'node:child_process';
import { createReadStream, createWriteStream } from 'node:fs';
import * as fs from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const projectPath = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const minFreeBytes = 512n * 1024n * 1024n;
const upstreamCommit = '19233b0dfca14658b2b4787169493660af5a655b';
const help = [
  'BetterPhoenix Windows native builder (Node.js 22+)', '',
  'Usage: node scripts/build-native.mjs [--desktop] [--test] [--out-dir <project-local path>]', '',
  '  --desktop    Build the standalone Windows desktop manager and adjacent renderer.',
  '  --test       Run native parser/config/font tests and launcher validation checks.',
  '  --out-dir    Output below this project\'s build/ directory (default: build/native).',
  '  --help       Show this help.', '',
  'Requires an installed MSVC x64 C++ toolset, Visual Studio Installer\'s vswhere.exe,',
  'and a Windows 10/11 SDK. Build Tools, Community, Professional and Enterprise are',
  'supported. No downloads, installations, RTK, or PowerShell are required.',
  'Output contains dist/, logs/, tmp/ and receipt.json. Tests never launch Discord.',
].join('\n');

function options(args) {
  const result = { test: false, desktop: false, outDir: 'build/native', help: false };
  let explicitOutput = false;
  for (let i = 0; i < args.length; i++) {
    if (args[i] === '--help' || args[i] === '-h') result.help = true;
    else if (args[i] === '--test') result.test = true;
    else if (args[i] === '--desktop') result.desktop = true;
    else if (args[i] === '--out-dir' && args[i + 1] && !args[i + 1].startsWith('--')) { result.outDir = args[++i]; explicitOutput = true; }
    else throw new Error('Unknown option or missing value: ' + args[i] + '. Use --help.');
  }
  if (result.desktop && !explicitOutput) result.outDir = 'build/desktop';
  return result;
}
function within(parent, child) {
  const relative = path.relative(parent, child);
  return relative === '' || (!path.isAbsolute(relative) && relative !== '..' && !relative.startsWith('..' + path.sep));
}
async function exists(file) { try { await fs.access(file); return true; } catch { return false; } }
async function prospectiveRealPath(input) {
  let current = path.resolve(input);
  const missing = [];
  for (;;) {
    try { return path.join(await fs.realpath(current), ...missing.reverse()); }
    catch (error) {
      if (error.code !== 'ENOENT') throw error;
      const parent = path.dirname(current);
      if (parent === current) throw error;
      missing.push(path.basename(current));
      current = parent;
    }
  }
}
async function safeDirectory(base, target) {
  const resolved = await prospectiveRealPath(target);
  if (!within(base, resolved)) throw new Error('Output link escapes its allowed directory: ' + target);
  await fs.mkdir(resolved, { recursive: true });
  const actual = await fs.realpath(resolved);
  if (!within(base, actual)) throw new Error('Output directory escaped its allowed location: ' + target);
  return actual;
}
async function safeFile(base, file) {
  if (!within(base, await prospectiveRealPath(file))) throw new Error('Output file escapes its allowed directory: ' + file);
  try { if ((await fs.lstat(file)).isSymbolicLink()) throw new Error('Refusing to replace an output symlink: ' + file); }
  catch (error) { if (error.code !== 'ENOENT') throw error; }
}
function versionCompare(a, b) {
  const left = a.split('.').map(Number), right = b.split('.').map(Number);
  for (let i = 0; i < Math.max(left.length, right.length); i++) {
    const delta = (left[i] || 0) - (right[i] || 0);
    if (delta) return delta;
  }
  return 0;
}
async function versions(dir) {
  try { return (await fs.readdir(dir, { withFileTypes: true })).filter(e => e.isDirectory() && /^\d+(?:\.\d+)+$/.test(e.name)).map(e => e.name).sort(versionCompare).reverse(); }
  catch (error) { if (error.code === 'ENOENT') return []; throw error; }
}
function scopedEnvironment(overrides) {
  const wanted = new Set(Object.keys(overrides).map(k => k.toUpperCase()));
  const environment = Object.fromEntries(Object.entries(process.env).filter(([key]) => !wanted.has(key.toUpperCase())));
  return { ...environment, ...overrides };
}
async function hash(file) {
  const sha = createHash('sha256');
  for await (const chunk of createReadStream(file)) sha.update(chunk);
  return sha.digest('hex');
}
async function writeJson(base, file, value) {
  await safeFile(base, file);
  await fs.writeFile(file, JSON.stringify(value, null, 2) + '\n', { encoding: 'utf8' });
}

async function build(config) {
  if (process.platform !== 'win32') throw new Error('Native builds require Windows x64 MSVC and a Windows SDK. No files were built.');
  if (Number(process.versions.node.split('.')[0]) < 22) throw new Error('Node.js 22 or newer is required.');
  const project = await fs.realpath(projectPath);
  const requested = path.resolve(projectPath, config.outDir);
  if (!within(path.join(projectPath, 'build'), requested)) throw new Error('--out-dir must be inside this project\'s build/ directory.');
  const buildRoot = await prospectiveRealPath(path.join(project, 'build'));
  const output = await prospectiveRealPath(requested);
  const drive = path.parse(project).root.toLowerCase();
  if (!within(project, buildRoot) || !within(buildRoot, output) || path.parse(output).root.toLowerCase() !== drive) {
    throw new Error('Resolved output must stay inside the project build/ directory on its physical drive. Junctions and symlinks cannot redirect the build elsewhere.');
  }
  const space = await fs.statfs(project, { bigint: true });
  const freeBytes = space.bavail * space.bsize;
  if (freeBytes < minFreeBytes) throw new Error('At least 512 MiB free is required on the project drive; ' + (Number(freeBytes) / 1048576).toFixed(0) + ' MiB is available. No build started.');
  await safeDirectory(project, buildRoot);
  await safeDirectory(buildRoot, output);
  const dist = await safeDirectory(output, path.join(output, 'dist'));
  const tempRoot = await safeDirectory(output, path.join(output, 'tmp'));
  const logRoot = await safeDirectory(output, path.join(output, 'logs'));
  const session = new Date().toISOString().replaceAll(':', '-') + '-' + randomUUID().slice(0, 8);
  const temp = await safeDirectory(output, path.join(tempRoot, session));
  const logs = await safeDirectory(output, path.join(logRoot, session));
  const receipt = { status: 'building', startedAtUtc: new Date().toISOString(), node: process.version, platform: process.platform,
    project, output, freeBytesAtStart: freeBytes.toString(), upstream: 'https://github.com/sh-ayu/phoenix-themes',
    commit: upstreamCommit, desktop: config.desktop, testsRequested: config.test, discordLaunched: false, steps: [], checks: [], artifacts: [] };
  const receiptPath = path.join(output, 'receipt.json');
  let stage;
  let env = scopedEnvironment({ TEMP: temp, TMP: temp });
  async function run(label, executable, args, expected = [0], timeout = 120000) {
    const number = String(receipt.steps.length + 1).padStart(2, '0');
    const logPath = path.join(logs, number + '-' + label.replace(/[^a-z0-9-]/gi, '-') + '.log');
    const stream = createWriteStream(logPath, { flags: 'wx' });
    const started = Date.now();
    const step = { label, executable, args, log: path.relative(output, logPath), exitCode: null, signal: null };
    receipt.steps.push(step);
    stream.write(JSON.stringify({ executable, args }) + '\n');
    let stdout = '', stderr = '', timedOut = false, logError;
    stream.on('error', error => { logError = error; });
    const childResult = await new Promise(resolve => {
      const child = spawn(executable, args, { cwd: stage || output, env, shell: false, windowsHide: true, stdio: ['ignore', 'pipe', 'pipe'] });
      const timer = setTimeout(() => { timedOut = true; child.kill(); }, timeout);
      child.stdout.on('data', data => { stream.write(data); stdout = (stdout + data.toString('utf8')).slice(-65536); });
      child.stderr.on('data', data => { stream.write(data); stderr = (stderr + data.toString('utf8')).slice(-65536); });
      child.once('error', error => { clearTimeout(timer); resolve({ error }); });
      child.once('close', (code, signal) => { clearTimeout(timer); resolve({ code, signal }); });
    });
    if (logError) throw new Error('Cannot write build log: ' + logError.message);
    await new Promise((resolve, reject) => { stream.once('error', reject); stream.end(resolve); });
    step.durationMs = Date.now() - started;
    step.exitCode = childResult.code ?? null;
    step.signal = childResult.signal ?? null;
    if (childResult.error) step.error = childResult.error.message;
    if (timedOut) step.error = 'Timed out; stopped only this build/test child process.';
    if (childResult.error || timedOut || !expected.includes(childResult.code)) {
      const diagnostics = (stderr || stdout).slice(-4500).trim();
      throw new Error(label + ' failed (' + (childResult.error?.code ?? childResult.code ?? childResult.signal ?? (timedOut ? 'timeout' : 'unknown')) + '). Log: ' + logPath + (diagnostics ? '\n' + diagnostics : ''));
    }
    return { stdout, stderr };
  }
  async function writableArtifacts() {
    for (const name of ['betterphoenix-native.exe', 'phoenix-themes.dll', ...(config.desktop ? ['betterphoenix.exe', 'betterphoenix-update.exe'] : [])]) {
      const file = path.join(dist, name);
      await safeFile(output, file);
      if (await exists(file)) {
        try { const handle = await fs.open(file, 'r+'); await handle.close(); }
        catch (error) { throw new Error('Cannot replace ' + file + ' (' + error.code + '). It may be loaded by Discord. Keep that client running and use --out-dir build/native/another-build, or quit the selected client before rebuilding this output.'); }
      }
    }
  }
  try {
    await writableArtifacts();
    // Minimal build environments may omit ProgramFiles; use standard locations on the OS drive too.
    const osDrive = path.parse(process.env.SystemRoot || process.execPath).root;
    const programFiles = [...new Set([process.env['ProgramFiles(x86)'], process.env.ProgramFiles, path.join(osDrive, 'Program Files (x86)'), path.join(osDrive, 'Program Files')].filter(Boolean))];
    const locatorCandidates = programFiles.map(p => path.join(p, 'Microsoft Visual Studio', 'Installer', 'vswhere.exe'));
    const locator = (await Promise.all(locatorCandidates.map(async file => await exists(file) ? file : null))).find(Boolean) || 'vswhere.exe';
    let installations;
    try { installations = JSON.parse((await run('discover-msvc', locator, ['-all', '-products', '*', '-requires', 'Microsoft.VisualStudio.Component.VC.Tools.x86.x64', '-format', 'json', '-utf8'])).stdout.replace(/^\uFEFF/, '')); }
    catch (error) { throw new Error('Could not discover installed MSVC tools with vswhere.exe. Add the C++ x64 workload and a Windows SDK to your Visual Studio installation; this builder never installs tools.\n' + error.message); }
    const toolsets = [];
    for (const install of installations) {
      const base = path.join(install.installationPath, 'VC', 'Tools', 'MSVC');
      for (const version of await versions(base)) {
        const folder = path.join(base, version), bin = path.join(folder, 'bin', 'Hostx64', 'x64');
        if (await exists(path.join(bin, 'cl.exe')) && await exists(path.join(bin, 'link.exe')) && await exists(path.join(folder, 'lib', 'x64', 'libcmt.lib'))) toolsets.push({ version, folder, bin, installation: install.installationPath, edition: install.productId });
      }
    }
    toolsets.sort((a, b) => versionCompare(b.version, a.version));
    const msvc = toolsets[0];
    if (!msvc) throw new Error('No usable installed MSVC Hostx64/x64 C++ toolset was found.');
    const sdkRoots = new Set([process.env.WindowsSdkDir, ...programFiles.map(p => path.join(p, 'Windows Kits', '10'))].filter(Boolean));
    for (const view of ['64', '32']) {
      const found = await run('discover-sdk-registry-' + view, path.join(process.env.SystemRoot || 'C:\\Windows', 'System32', 'reg.exe'), ['query', 'HKLM\\SOFTWARE\\Microsoft\\Windows Kits\\Installed Roots', '/v', 'KitsRoot10', '/reg:' + view], [0, 1]);
      const value = found.stdout.match(/KitsRoot10\s+REG_(?:EXPAND_)?SZ\s+(.+)/i)?.[1]?.trim();
      if (value) sdkRoots.add(value.replace(/%([^%]+)%/g, (_, key) => process.env[key] || '%' + key + '%'));
    }
    const sdks = [];
    for (const sdkRoot of sdkRoots) {
      for (const version of await versions(path.join(sdkRoot, 'Include'))) {
        const inc = path.join(sdkRoot, 'Include', version), lib = path.join(sdkRoot, 'Lib', version);
        if (await exists(path.join(inc, 'um', 'windows.h')) && await exists(path.join(inc, 'ucrt', 'stdio.h')) && await exists(path.join(inc, 'shared', 'sdkddkver.h')) && await exists(path.join(lib, 'um', 'x64', 'kernel32.lib')) && await exists(path.join(lib, 'ucrt', 'x64', 'ucrt.lib'))) sdks.push({ version, root: sdkRoot, inc, lib });
      }
    }
    sdks.sort((a, b) => versionCompare(b.version, a.version));
    const sdk = sdks[0];
    if (!sdk) throw new Error('No complete installed Windows SDK with x64 libraries was found.');
    receipt.toolchain = { msvc: msvc.version, installation: msvc.installation, edition: msvc.edition, sdk: sdk.version, sdkRoot: sdk.root };
    const includes = [path.join(msvc.folder, 'include'), ...['ucrt', 'shared', 'um', 'winrt'].map(p => path.join(sdk.inc, p))];
    const sdkBin = path.join(sdk.root, 'bin', sdk.version, 'x64');
    if (config.desktop) {
      const cppwinrt = path.join(sdk.inc, 'cppwinrt');
      if (!await exists(path.join(cppwinrt, 'winrt', 'Windows.Data.Json.h'))) throw new Error('The installed Windows SDK needs its C++/WinRT headers for the desktop manager.');
      includes.push(cppwinrt);
      if (!await exists(path.join(sdkBin, 'rc.exe'))) throw new Error('The installed Windows SDK needs its x64 resource compiler (rc.exe) to embed the desktop manifest.');
    }
    const libs = [path.join(msvc.folder, 'lib', 'x64'), path.join(sdk.lib, 'ucrt', 'x64'), path.join(sdk.lib, 'um', 'x64')];
    env = scopedEnvironment({ TEMP: temp, TMP: temp, PATH: [msvc.bin, sdkBin, process.env.PATH || process.env.Path || ''].join(path.delimiter), INCLUDE: includes.join(';'), LIB: libs.join(';') });
    stage = await fs.mkdtemp(path.join(output, '.staging-'));
    const actualStage = await fs.realpath(stage);
    if (!within(output, actualStage)) throw new Error('Staging directory escaped its allowed output.');
    stage = actualStage;
    const stageDist = await safeDirectory(stage, path.join(stage, 'dist'));
    const obj = await safeDirectory(stage, path.join(stage, 'obj'));
    const vendor = path.join(project, 'vendor', 'phoenix-themes');
    const cl = path.join(msvc.bin, 'cl.exe');
    const minhook = path.join(vendor, 'third_party', 'minhook', 'src');
    const objectFiles = [];
    console.log('Building with MSVC ' + msvc.version + ', Windows SDK ' + sdk.version + '.');
    for (const [name, source] of [['buffer', 'buffer.c'], ['hook', 'hook.c'], ['trampoline', 'trampoline.c'], ['hde64', path.join('hde', 'hde64.c')]]) {
      const file = path.join(obj, 'mh-' + name + '.obj'); objectFiles.push(file);
      await run('compile-minhook-' + name, cl, ['/nologo', '/c', '/O2', '/MT', '/W3', '/Fo' + file, path.join(minhook, source)]);
    }
    const common = ['/nologo', '/std:c++17', '/utf-8', '/O2', '/MT', '/W4', '/WX', '/EHsc'];
    const dll = path.join(stageDist, 'phoenix-themes.dll');
    const launcher = path.join(stageDist, 'betterphoenix-native.exe');
    await run('compile-native-dll', cl, [...common, '/LD', '/Fo' + path.join(obj, 'phoenix-themes.obj'), path.join(vendor, 'src', 'phoenix_themes.cpp'), ...objectFiles, '/Fe' + dll, '/link', '/IMPLIB:' + path.join(obj, 'phoenix-themes.lib'), 'user32.lib', 'dwrite.lib', 'dwmapi.lib', 'ole32.lib', 'uuid.lib', 'comdlg32.lib', 'shell32.lib', 'windowscodecs.lib']);
    await run('compile-native-launcher', cl, [...common, '/Fo' + path.join(obj, 'launcher.obj'), path.join(vendor, 'src', 'launcher.cpp'), '/Fe' + launcher, 'user32.lib', 'kernel32.lib', 'shell32.lib']);
    const themeDir = await safeDirectory(stage, path.join(stageDist, 'themes'));
    for (const entry of await fs.readdir(path.join(vendor, 'themes'))) if (entry.endsWith('.theme.css')) await fs.copyFile(path.join(vendor, 'themes', entry), path.join(themeDir, entry));
    for (const [source, target] of [['LICENSE', 'LICENSE-Phoenix-Themes.txt'], [path.join('third_party', 'minhook', 'LICENSE.txt'), 'LICENSE-MinHook.txt']]) await fs.copyFile(path.join(vendor, source), path.join(stageDist, target));
    const publishNames = ['betterphoenix-native.exe', 'phoenix-themes.dll', 'LICENSE-Phoenix-Themes.txt', 'LICENSE-MinHook.txt'];
    if (config.desktop) {
      const desktopSource = path.join(project, 'native', 'desktop');
      const desktopVersion = JSON.parse(await fs.readFile(path.join(project, 'package.json'), 'utf8')).version;
      if (!/^\d+\.\d+\.\d+$/.test(desktopVersion)) throw new Error('The desktop release version must be a stable semantic version.');
      const desktopCommon = ['/nologo', '/std:c++20', '/utf-8', '/O2', '/MT', '/W4', '/WX', '/EHsc', '/DUNICODE', '/D_UNICODE', '/DWIN32_LEAN_AND_MEAN', '/DNOMINMAX', '/DBETTERPHOENIX_VERSION="' + desktopVersion + '"'];
      const desktopObjects = [];
      for (const name of ['core', 'images', 'updates', 'main']) {
        const object = path.join(obj, 'desktop-' + name + '.obj');
        await run('compile-desktop-' + name, cl, [...desktopCommon, '/c', '/Fo' + object, path.join(desktopSource, name + '.cpp')]);
        desktopObjects.push(object);
      }
      await embedVencordTools(path.join(obj, 'vencord_bundle.hpp'));
      const hostObject = path.join(obj, 'plugin-host.obj');
      await run('compile-plugin-host', cl, [...desktopCommon, '/I' + obj, '/c', '/Fo' + hostObject, path.join(project, 'native', 'plugins', 'host.cpp')]);
      desktopObjects.push(hostObject);
      // Shared JS compatibility runtime: QuickJS-NG v0.18.0 amalgamated
      // embedding distribution (VS2022 + Clang supported build/runtime;
      // pinned tag, see vendor/quickjs-ng/HASHES-SHA256.txt). MSVC 14.44
      // defines __STDC_NO_ATOMICS__ under /std:c11, so the documented
      // Clang route is used for this one unit (same MSVC ABI, links fine).
      let clangCl = null;
      for (const candidate of ['C:\\Program Files\\LLVM\\bin\\clang-cl.exe']) {
        if (await exists(candidate)) { clangCl = candidate; break; }
      }
      if (!clangCl) throw new Error('QuickJS-NG needs clang-cl (C11 atomics on Windows); install LLVM or set the path.');
      const quickJsObject = path.join(obj, 'quickjs-ng.obj');
      await run('compile-quickjs-ng', clangCl, ['/nologo', '/c', '/O2', '/MT', '/std:c11', '/Fo' + quickJsObject, path.join(project, 'vendor', 'quickjs-ng', 'quickjs-amalgam.c')]);
      desktopObjects.push(quickJsObject);
      const jsCompatObject = path.join(obj, 'js-compat.obj');
      await run('compile-js-compat', cl, [...desktopCommon, '/I' + obj, '/I' + path.join(project, 'vendor', 'quickjs-ng'), '/c', '/Fo' + jsCompatObject, path.join(project, 'native', 'plugins', 'compat', 'js_compat.cpp')]);
      desktopObjects.push(jsCompatObject);
      const musicObject = path.join(obj, 'music.obj');
      await run('compile-music', cl, [...desktopCommon, '/c', '/Fo' + musicObject, path.join(project, 'native', 'plugins', 'music.cpp')]);
      desktopObjects.push(musicObject);
      // Published Windows assembly identity; this is platform linkage metadata.
      // https://learn.microsoft.com/en-us/windows/win32/controls/cookbook-overview
      const commonControlsAssemblyIdentity = '6595b64144ccf1df';
      const commonControlsDependency = "/MANIFESTDEPENDENCY:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='amd64' publicKeyToken='" + commonControlsAssemblyIdentity + "' language='*'";
      const desktopLibs = ['user32.lib', 'gdi32.lib', 'gdiplus.lib', 'comctl32.lib', 'comdlg32.lib', 'shell32.lib', 'ole32.lib', 'oleaut32.lib', 'uuid.lib', 'dwmapi.lib', 'uxtheme.lib', 'windowscodecs.lib', 'bcrypt.lib', 'windowsapp.lib', 'runtimeobject.lib', 'shlwapi.lib', 'winhttp.lib'];
      // Keep the established eight-file update contract. The executable carries
      // the built-in package, while the user's plugins live outside these files.
      const builtins = ['plugin.json', 'assets/oneko-original.js', 'assets/oneko.gif', 'assets/oneko-LICENSE.txt'];
      const resourceScript = path.join(stage, 'builtin.rc');
      const resourceObject = path.join(obj, 'builtin.res');
      const resources = [];
      for (const [i, relative] of builtins.entries()) {
        const file = path.join(project, 'plugins', 'oneko-js', relative);
        const digest = await hash(file);
        if ((i === 1 && digest !== 'e5e069ce9461a882e2b39ec00fd576925f1240b7558ffedd70320bc4372c196f') ||
            (i === 2 && digest !== 'f4c5688eb8ee6f22b08ab8df361222307dc6fe2d5bdcfa12582cea694707e66d'))
          throw new Error('Oneko source or sprite differs from the pinned original.');
        await fs.copyFile(file, path.join(stage, 'builtin-' + i + '.bin'));
        resources.push((2001 + i) + ' RCDATA "builtin-' + i + '.bin"');
      }
      await fs.writeFile(resourceScript, resources.join('\r\n') + '\r\n');
      await run('compile-builtin-resources', path.join(sdkBin, 'rc.exe'), ['/nologo', '/fo', resourceObject, resourceScript]);
      await run('link-desktop', path.join(msvc.bin, 'link.exe'), ['/nologo', '/MACHINE:X64', '/SUBSYSTEM:WINDOWS', '/DYNAMICBASE', '/NXCOMPAT', '/MANIFEST:EMBED', commonControlsDependency, '/OUT:' + path.join(stageDist, 'betterphoenix.exe'), ...desktopObjects, resourceObject, ...desktopLibs]);
      if (config.test) {
        await run('verify-vencord-fixtures', process.execPath, [path.join(project, 'scripts', 'verify-vencord-fixtures.mjs')]);
        const domObject = path.join(obj, 'plugin-surface.obj');
        await run('compile-plugin-surface', cl, [...desktopCommon, '/I' + path.join(project, 'vendor', 'quickjs-ng'), '/I' + path.join(project, 'native', 'plugins', 'compat'), '/c', '/Fo' + domObject, path.join(project, 'native', 'probe', 'dom_paint_live.cpp')]);
        const domExe = path.join(temp, 'plugin-surface.exe');
        await run('link-plugin-surface', cl, [domObject, jsCompatObject, quickJsObject, musicObject, '/Fe' + domExe, '/link', '/SUBSYSTEM:CONSOLE', ...desktopLibs]);
        const fixture = path.join(project, 'tests', 'fixtures', 'plugin-surface.js');
        const sprite = path.join(project, 'plugins', 'oneko', 'assets', 'oneko.gif');
        const roots = [0, 1].map(() => path.join(temp, 'bp-probe-' + randomUUID()));
        const results = await Promise.allSettled(roots.map(async (root, index) => {
          const result = await run('plugin-surface-' + index, domExe, [fixture, sprite, root], [0], 30000);
          if (!result.stdout.includes('PASS isolated plugin surface and teardown')) throw new Error('Incomplete surface probe');
          for (const [seq, color] of [[1, '2941c3ff'], [2, 'e56217ff']]) {
            const base = path.join(root, 'frame-' + seq);
            const meta = JSON.parse(await fs.readFile(base + '.json', 'utf8'));
            const data = await fs.readFile(base + '.bgra');
            if (meta.seq !== seq || meta.w !== 320 || meta.h !== 22 || data.length !== meta.w * meta.h * 4 ||
                data.subarray(0, 4).toString('hex') !== color ||
                data.subarray(-4).toString('hex') !== color) throw new Error('Incorrect frame ' + seq + ' in ' + root);
          }
        }));
        for (const result of results) if (result.status === 'rejected') throw result.reason;
        // Reusing either completed workspace must fail before the runtime starts.
        await run('reject-stale-surface', domExe, [fixture, sprite, roots[0]], [2]);
        receipt.checks.push({ name: 'isolated-plugin-surface', passed: true, mode: 'fake-window',
          concurrentProcesses: roots.length, framesPerProcess: 2, staleWorkspaceRejected: true,
          fixtureSha256: await hash(fixture), spriteSha256: await hash(sprite) });
      }
      // Plugins are native DLLs loaded by the desktop host at runtime.
      const pluginDir = await safeDirectory(stage, path.join(stageDist, 'plugins', 'oneko'));
      await run('compile-plugin-oneko', cl, [...desktopCommon, '/LD', '/Fo' + path.join(obj, 'plugin-oneko.obj'), path.join(project, 'plugins', 'oneko', 'oneko.cpp'), '/Fe' + path.join(pluginDir, 'oneko.dll'), 'user32.lib', 'gdi32.lib', 'gdiplus.lib']);
      await fs.copyFile(path.join(project, 'plugins', 'oneko', 'plugin.json'), path.join(pluginDir, 'plugin.json'));
      // Packaging check: the pinned original sprite must ship byte-identical.
      const crypto = await import('node:crypto');
      const pinnedSprite = path.join(project, 'plugins', 'oneko', 'assets', 'oneko.gif');
      const spriteBytes = await fs.readFile(pinnedSprite);
      const spriteHash = crypto.createHash('sha256').update(spriteBytes).digest('hex');
      if (spriteHash !== 'f4c5688eb8ee6f22b08ab8df361222307dc6fe2d5bdcfa12582cea694707e66d') {
        throw new Error(`oneko.gif does not match the pinned SHA-256 (${spriteHash}); refusing to publish substitute art.`);
      }
      const assetsDir = await safeDirectory(stage, path.join(pluginDir, 'assets'));
      await fs.copyFile(pinnedSprite, path.join(assetsDir, 'oneko.gif'));
      await fs.copyFile(path.join(project, 'plugins', 'oneko', 'assets', 'oneko-LICENSE.txt'), path.join(assetsDir, 'oneko-LICENSE.txt'));
      await fs.copyFile(path.join(project, 'plugins', 'oneko', 'PROVENANCE.md'), path.join(pluginDir, 'PROVENANCE.md'));
      // Original-JS plugin package: unmodified source + original sprite.
      const onekoJsDir = await safeDirectory(stage, path.join(stageDist, 'plugins', 'oneko-js'));
      await fs.copyFile(path.join(project, 'plugins', 'oneko-js', 'plugin.json'), path.join(onekoJsDir, 'plugin.json'));
      const onekoJsAssets = await safeDirectory(stage, path.join(onekoJsDir, 'assets'));
      for (const name of ['oneko-original.js', 'oneko.gif', 'oneko-LICENSE.txt']) await fs.copyFile(path.join(project, 'plugins', 'oneko-js', 'assets', name), path.join(onekoJsAssets, name));
      if (config.test) {
        // Behavioral parity gate against the pinned original engine.
        const parityTests = path.join(stage, 'oneko-parity-tests.exe');
        await run('compile-oneko-parity-tests', cl, [...desktopCommon, '/Fo' + path.join(obj, 'oneko-parity-tests.obj'), path.join(project, 'plugins', 'oneko', 'oneko_parity_tests.cpp'), '/Fe' + parityTests]);
        const parity = await run('test-oneko-engine-parity', parityTests, [], [0], 30000);
        if (!parity.stdout.includes('PASS')) throw new Error('Oneko parity tests did not report PASS; inspect the retained log.');
        receipt.checks.push({ name: 'oneko-engine-parity', passed: true });
        // Independent differential gate: retained original JS in a stub vs native.
        const sequenceExe = path.join(stage, 'oneko-sequence.exe');
        await run('compile-oneko-sequence', cl, [...desktopCommon, '/Fo' + path.join(obj, 'oneko-sequence.obj'), path.join(project, 'plugins', 'oneko', 'oneko_sequence.cpp'), '/Fe' + sequenceExe]);
        const differential = await run('test-oneko-differential', process.execPath, [path.join(project, 'scripts', 'oneko-differential.mjs'), sequenceExe], [0], 30000);
        if (!differential.stdout.includes('PASS')) throw new Error('Oneko differential parity did not report PASS; inspect the retained log.');
        receipt.checks.push({ name: 'oneko-differential-parity', passed: true });
        // Live adapter gate: ORIGINAL oneko.js through the shared JS runtime
        // via the real PluginHost, with start/stop/cleanup and overhead metrics.
        const liveTests = path.join(stage, 'oneko-js-live-tests.exe');
        await run('compile-oneko-js-live-tests', cl, [...desktopCommon, '/Fo' + path.join(obj, 'oneko-js-live-tests.obj'), path.join(project, 'native', 'plugins', 'compat', 'oneko_js_live_tests.cpp'), '/Fe' + liveTests, ...desktopObjects.slice(4), ...desktopLibs]);
        const liveWorkspace = await safeDirectory(stage, path.join(stage, 'oneko-js-live-workspace', 'plugins', 'oneko-js'));
        for (const rel of ['plugin.json', 'assets/oneko-original.js', 'assets/oneko.gif']) {
          const target = path.join(liveWorkspace, rel); await safeFile(stage, target);
          await fs.mkdir(path.dirname(target), { recursive: true });
          await fs.copyFile(path.join(project, 'plugins', 'oneko-js', rel), target);
        }
        // Second, distinct source proving two runtimes never cross-mutate.
        const marker = path.join(liveWorkspace, '..', '..', 'marker.js'); await safeFile(stage, marker);
        await fs.writeFile(marker, '(function(){document.createElement("div").style.backgroundPosition="0px 0px";var el=document.createElement("div");el.style.backgroundPosition="-96px -96px";document.body.appendChild(el);window.requestAnimationFrame(function(){});})();\n');
        const bdOneko = path.join(project, 'tests', 'fixtures', 'oneko-betterdiscord', 'oneko.plugin.js');
        if (createHash('sha256').update(await fs.readFile(bdOneko)).digest('hex') !== '15763a12a7b843aac424741223712f87190a8a93b030fef6ae3dd07d7932cc38')
          throw Error('The pinned BetterDiscord Oneko plugin changed.');
        const live = await run('test-oneko-js-live-adapter', liveTests, [path.join(stage, 'oneko-js-live-workspace'), path.join(project, 'tests', 'fixtures', 'bd-package', 'ts-fixture', 'index.ts'), bdOneko], [0], 60000);
        if (!live.stdout.includes('PASS oneko-original-wrapper offline-fetch sprite stop reload'))
          throw new Error('Original Vencord wrapper did not run from the local source.');
        if (!live.stdout.includes('PASS betterdiscord-oneko unmodified offline-fetch pixels lazy-react stop reload'))
          throw Error('Original BetterDiscord wrapper did not pass its offline lifecycle checks.');
        receipt.checks.push({ name: 'oneko-original-wrapper', passed: true, wrappers: ['Vencord','BetterDiscord'] });
        if (!live.stdout.includes('PASS oneko-js-live')) throw new Error('Oneko JS live adapter did not report PASS; inspect the retained log.');
        receipt.checks.push({ name: 'oneko-js-live-adapter', passed: true, metrics: live.stdout.trim() });
        // Retain the exact binary for post-run crash diagnosis (monitoring
        // requires the tested hash, not a rebuilt approximation).
        await fs.copyFile(liveTests, path.join(output, 'oneko-js-live-tests.exe'));
        // Live gate for the ORIGINAL Vencord spotifyControls bundle: the
        // unmodified bundle evaluates in the shared JS runtime through the
        // real PluginHost (no browser surface), with start/stop/cleanup.
        const musicTests = path.join(stage, 'music-tests.exe');
        await run('compile-music-tests', cl, [...desktopCommon, '/Fo' + path.join(obj, 'music-tests.obj'), path.join(project, 'native', 'probe', 'music_tests.cpp'), musicObject, jsCompatObject, quickJsObject, '/Fe' + musicTests, ...desktopLibs]);
        const music = await run('test-music-selection', musicTests, [], [0], 15000);
        if (!music.stdout.includes('PASS explicit repeat and shuffle targets independent of current state') ||
            !music.stdout.includes('PASS music-selection')) throw new Error('Missing media selection test result.');
        receipt.checks.push({ name: 'music-selection', passed: true, metrics: music.stdout.trim() });
        await safeFile(output, path.join(output, 'music-tests.exe'));
        await fs.copyFile(musicTests, path.join(output, 'music-tests.exe'));
        const spotifyLiveTests = path.join(stage, 'spotify-js-live-tests.exe');
        await run('compile-spotify-js-live-tests', cl, [...desktopCommon, '/Fo' + path.join(obj, 'spotify-js-live-tests.obj'), path.join(project, 'native', 'plugins', 'compat', 'spotify_js_live_tests.cpp'), '/Fe' + spotifyLiveTests, ...desktopObjects.slice(4), ...desktopLibs]);
        for (const [id, pkg, entry] of [['SpotifyControls', 'spotify-controls-js', ''], ['SpotifyCrack', 'spotify-crack-js', 'index.ts']]) {
          const folder = await safeDirectory(stage, path.join(stage, 'source-' + pkg));
          const result = await run('test-source-' + pkg, spotifyLiveTests,
            [folder, id, path.join(project, 'plugins', pkg, 'upstream', entry)], [0], 60000);
          if (!result.stdout.includes('PASS local-source-install disabled remove undo') ||
              !result.stdout.includes(entry ? 'PASS unsupported-webpack-patches' : 'PASS spotify-js-live original-tree css svg events retirement pixels native-input'))
            throw new Error(id + ' local source gate failed.');
          if (!entry) {
            if (!result.stdout.includes('PASS original SVG Quick CSS scoped pixels important nested fallback clear'))
              throw Error('Quick CSS failed to style and restore the original plugin.');
            if (!result.stdout.includes('PASS original keyboard SVG names MSAA bounds timeline menu Tab Enter repeat Escape'))
              throw Error('Missing original component keyboard and accessibility checks.');
            if (!result.stdout.includes('PASS original title tooltips track artist album delay pixels leave'))
              throw Error('The original title tooltips did not display or dismiss.');
            if (!result.stdout.includes('PASS original CSS timed reveal'))
              throw Error('The original controls did not transition and restore their height.');
            if (!result.stdout.includes('PASS original slider CSS hover thumb override captured-drag seek'))
              throw Error('Original slider styles or native drag callbacks did not run.');
            if (!result.stdout.includes('PASS original context menus mouse keyboard icons labels copy link volume escape'))
              throw Error('Original menu callbacks did not run.');
            for (const file of ['song-menu.png', 'album-menu.png']) {
              await safeFile(logs, path.join(logs, file));
              await fs.copyFile(path.join(folder, file), path.join(logs, file));
            }
          }
          receipt.checks.push({ name: 'source-' + pkg, passed: true, metrics: result.stdout.trim() });
        }
        const spotifyLiveWorkspace = await safeDirectory(stage, path.join(stage, 'spotify-js-live-workspace', 'plugins', 'spotify-controls-js'));
        for (const rel of ['plugin.json', 'bundle/spotify-controls-js-bundle.js']) {
          const target = path.join(spotifyLiveWorkspace, rel); await safeFile(stage, target);
          await fs.mkdir(path.dirname(target), { recursive: true });
          await fs.copyFile(path.join(project, 'plugins', 'spotify-controls-js', rel), target);
        }
        const spotifyLive = await run('test-spotify-js-live-adapter', spotifyLiveTests, [path.join(stage, 'spotify-js-live-workspace')], [0], 60000);
        if (!spotifyLive.stdout.includes('PASS spotify-js-live original-tree css svg events retirement pixels native-input')) throw new Error('Spotify JS live adapter did not report PASS; inspect the retained log.');
        receipt.checks.push({ name: 'spotify-js-live-adapter', passed: true, metrics: spotifyLive.stdout.trim() });
        // A patch-only package must report that the requested Webpack target is unavailable.
        const crackWorkspace = await safeDirectory(stage, path.join(stage, 'spotify-crack-live-workspace', 'plugins', 'spotify-crack-js'));
        for (const rel of ['plugin.json', 'bundle/spotify-crack-js-bundle.js']) {
          const target = path.join(crackWorkspace, rel); await safeFile(stage, target);
          await fs.mkdir(path.dirname(target), { recursive: true });
          await fs.copyFile(path.join(project, 'plugins', 'spotify-crack-js', rel), target);
        }
        const crackLive = await run('test-spotify-crack-js-live-adapter', spotifyLiveTests, [path.join(stage, 'spotify-crack-live-workspace'), 'spotify-crack-js'], [0], 60000);
        if (!crackLive.stdout.includes('PASS unsupported-webpack-patches')) throw new Error('SpotifyCrack JS live adapter did not report PASS; inspect the retained log.');
        receipt.checks.push({ name: 'spotify-crack-unsupported', passed: true, metrics: crackLive.stdout.trim() });
        // Shared BD/Vencord package gate: generic discovery of
        // manifest.json + index.js packages, shared console/timer/storage
        // contracts, actionable rejection of BdApi and TypeScript sources.
        const bdTests = path.join(stage, 'bd-package-tests.exe');
        await run('compile-bd-package-tests', cl, [...desktopCommon, '/Fo' + path.join(obj, 'bd-package-tests.obj'), path.join(project, 'native', 'plugins', 'compat', 'bd_package_tests.cpp'), '/Fe' + bdTests, ...desktopObjects.slice(4), ...desktopLibs]);
        const bdWorkspace = await safeDirectory(stage, path.join(stage, 'bd-package-workspace', 'plugins'));
        await fs.cp(path.join(project, 'tests', 'fixtures', 'bd-package'), bdWorkspace, { recursive: true });
        await fs.cp(path.join(project, 'examples', 'local-clock'), path.join(bdWorkspace, 'local-clock'), { recursive: true });
        await fs.copyFile(path.join(project, 'examples', 'WelcomeBack.plugin.js'), path.join(stage, 'bd-package-workspace', 'WelcomeBack.plugin.js'));
        const bd = await run('test-bd-package-discovery', bdTests, [path.join(stage, 'bd-package-workspace'),
          path.join(stage, 'dist', 'betterphoenix.exe'), path.join(project, 'examples', 'click-counter'),
          path.join(project, 'tests', 'fixtures', 'flux')], [0], 60000);
        if (!bd.stdout.includes('PASS')) throw new Error('BD package discovery gate did not report PASS; inspect the retained log.');
        if (!bd.stdout.includes('PASS source-graph independent local-only duplicate rejection cached-modules') ||
            !bd.stdout.includes('PASS folder modules cache cycles JSON CSS disabled local copy limits reload archive undo') ||
            !bd.stdout.includes('PASS folder example original CSS pixels click notice persisted count cleanup') ||
            !bd.stdout.includes('PASS elapsed timer independent of input frames') ||
            !bd.stdout.includes('PASS BetterDiscord key cancellation focus CSS range accessibility replacement cleanup') ||
            !bd.stdout.includes('PASS Flux declarations shared lookup order mutation isolation errors cleanup restart read-only media') ||
            !bd.stdout.includes('PASS BetterDiscord Patcher bound static ordering dispatcher cleanup isolation reload') ||
            !bd.stdout.includes('PASS linked plugins metadata missing cycle approval rollback restart reverse shutdown removal') ||
            !bd.stdout.includes('PASS isolated BetterDiscord and Vencord registry startup rollback toggles restart removal') ||
            !bd.stdout.includes('PASS isolated Quick CSS startup coalesced preview removal same window') ||
            !bd.stdout.includes('PASS isolated keyboard worker callback visibility and shutdown') ||
            !bd.stdout.includes('PASS DOM ranges input change step coalescing clamp cancellation replacement') ||
            !bd.stdout.includes('PASS BetterDiscord tooltips enter leave disabled manual placement pixels removal cleanup') ||
            !bd.stdout.includes('PASS BetterDiscord CSS grouped opacity reversal preferences idle timer cleanup') ||
            !bd.stdout.includes('PASS BetterDiscord React Patcher button text pixels state restoration') ||
            !bd.stdout.includes('PASS betterdiscord-react native-click state CSS portal rerender effect-cleanup') ||
            !bd.stdout.includes('PASS independent BetterDiscord menu group disabled toggle callbacks hide stop') ||
            !bd.stdout.includes('PASS bd-package-discovery')) throw new Error('Incomplete package checks.');
        receipt.checks.push({ name: 'bd-package-discovery', passed: true, metrics: bd.stdout.trim() });
        await fs.copyFile(bdTests, path.join(output, 'bd-package-tests.exe'));
        // Validate the actual compiled contract, including strict rejection of unsupported selectors.
        const compiler = path.join(stage, 'theme-compiler.exe');
        await run('compile-theme-compiler', cl, [...desktopCommon, '/Fo' + path.join(obj, 'theme-compiler.obj'),
          path.join(desktopSource, 'theme_compiler.cpp'), ...desktopObjects.slice(0, 3), '/Fe' + compiler, ...desktopLibs]);
        const cssTool = name => [path.join(project, 'scripts', name + '.mjs'), '--build-dir', stage];
        const partial = path.join(project, 'tests', 'fixtures', 'theme-palette.theme.css');
        const supported = path.join(project, 'tests', 'fixtures', 'theme-valid.theme.css');
        const validateCss = cssTool('validate-theme-css');
        const themeValid = await run('validate-theme-css-fixture', process.execPath, [...validateCss, supported], [0], 30000);
        const rejected = await run('reject-unmapped-selectors', process.execPath, [...validateCss, partial], [1], 30000);
        if (!rejected.stderr.includes('1 skipped')) throw new Error('Expected an unsupported selector diagnostic.');
        receipt.checks.push({ name: 'theme-css-validator', passed: true, metrics: themeValid.stdout.trim() });
        const convert = async (file, label, count) => {
          const target = path.join(stage, label + '.json');
          const result = await run(label, process.execPath, [...cssTool('extract-theme-palette'), file, '--out', target], [0], 30000);
          const { colors } = JSON.parse(await fs.readFile(target, 'utf8'));
          if (!result.stdout.includes(count + '/8 colors') || Object.keys(colors).length !== 8 ||
              !Object.values(colors).every(value => /^#[0-9a-f]{6}$/.test(value)))
            throw new Error('Invalid compiled palette: ' + label);
          return colors;
        };
        const all = await convert(partial, 'extract-theme-palette-fixture', 8);
        const few = await convert(supported, 'extract-theme-defaults', 2);
        if (all.chat !== '#2b2d31' || all.accent !== '#5865f2' || few.chat !== '#aabbcc' || few.accent !== '#1450f0')
          throw new Error('Compiled palette color mismatch.');
        receipt.checks.push({ name: 'theme-palette-extractor', passed: true, fixtures: 2 });
        await fs.copyFile(compiler, path.join(output, 'theme-compiler.exe'));
      }
      await run('compile-update-helper', cl, [...desktopCommon, '/Fo' + path.join(obj, 'desktop-update-apply.obj'), path.join(desktopSource, 'update_apply.cpp'), ...desktopObjects.slice(0, 3), '/Fe' + path.join(stageDist, 'betterphoenix-update.exe'), ...desktopLibs, '/link', '/SUBSYSTEM:WINDOWS', '/DYNAMICBASE', '/NXCOMPAT', '/MANIFEST:EMBED']);
      publishNames.push('betterphoenix.exe', 'betterphoenix-update.exe', 'LICENSE-BetterPhoenix.txt', 'NOTICE-BetterPhoenix.txt');
      await fs.copyFile(path.join(project, 'LICENSE'), path.join(stageDist, 'LICENSE-BetterPhoenix.txt'));
      const notices = await Promise.all(['NOTICE', 'vendor/quickjs-ng/LICENSE', 'plugins/oneko-js/assets/oneko-LICENSE.txt', 'scripts/vencord-tools/NOTICE.txt']
        .map(file => fs.readFile(path.join(project, file), 'utf8')));
      await fs.writeFile(path.join(stageDist, 'NOTICE-BetterPhoenix.txt'),
        notices[0] + '\nQuickJS-NG\n' + notices[1] + '\nOneko by adryd\n' + notices[2] + '\nVencord source importer and shared plugin host\n' + notices[3]);
      if (config.test) {
        const tests = path.join(stage, 'desktop-core-tests.exe');
        await run('compile-desktop-core-tests', cl, [...desktopCommon, '/Fo' + path.join(obj, 'desktop-core-tests.obj'), path.join(desktopSource, 'core_tests.cpp'), ...desktopObjects.slice(0, 2), '/Fe' + tests, ...desktopLibs]);
        const testWorkspace = await safeDirectory(stage, path.join(stage, 'desktop-test-workspace'));
        const result = await run('test-desktop-model-and-images', tests, [testWorkspace, path.join(project, 'tests', 'fixtures', 'theme-contract.json')], [0], 30000);
        if (!result.stdout.includes('PASS plugin window discovery identity selection isolation restart and update') || !result.stdout.includes('PASS: Native desktop core:'))
          throw new Error('Desktop model or window selection tests did not report PASS.');
        receipt.checks.push({ name: 'desktop-model-and-images', passed: true });
        const updateTests = path.join(stage, 'desktop-update-tests.exe');
        await run('compile-desktop-update-tests', cl, [...desktopCommon, '/Fo' + path.join(obj, 'desktop-update-tests.obj'), path.join(desktopSource, 'update_tests.cpp'), ...desktopObjects.slice(0, 3), '/Fe' + updateTests, ...desktopLibs]);
        // Allow for two nested production GUID names in long checkout paths.
        const updateWorkspace = await safeDirectory(stage, path.join(stage, 'us'));
        const updateResult = await run('test-desktop-updates-offline', updateTests, [updateWorkspace], [0], 30000);
        if (!updateResult.stdout.includes('PASS')) throw new Error('Updater tests did not report PASS; inspect the retained log.');
        receipt.checks.push({ name: 'desktop-updates-offline', passed: true });
        const applyTests = path.join(stage, 'desktop-update-apply-tests.exe');
        await run('compile-update-transactions', cl, [...desktopCommon, '/Zi', '/Fd' + path.join(obj, 'update-transaction-compiler.pdb'), '/Fo' + path.join(obj, 'desktop-update-apply-tests.obj'), path.join(desktopSource, 'update_apply_tests.cpp'), ...desktopObjects.slice(0, 3), '/Fe' + applyTests, ...desktopLibs, '/link', '/SUBSYSTEM:CONSOLE', '/DEBUG', '/PDB:' + path.join(stage, 'update-transactions.pdb'), '/MAP:' + path.join(stage, 'update-transactions.map')]);
        // Leave room for nested rollback fixtures and UUIDs under Win32 MAX_PATH.
        const applyWorkspace = await safeDirectory(stage, path.join(stage, 'ua'));
        const applyResult = await run('test-update-transactions', applyTests, [applyWorkspace], [0], 30000);
        if (!applyResult.stdout.includes('PASS')) throw new Error('Update transaction tests did not report PASS; inspect the retained log.');
        receipt.checks.push({ name: 'update-file-transactions', passed: true });
        const idleProbe = path.join(stage, 'manager-idle.exe');
        await run('compile-manager-idle-probe', cl, [...common, '/Fo' + path.join(obj, 'manager-idle.obj'), path.join(project, 'native', 'probe', 'manager_idle.cpp'), '/Fe' + idleProbe, 'user32.lib', 'psapi.lib']);
        await fs.copyFile(idleProbe, path.join(output, 'manager-idle.exe'));
        const uiTests = path.join(stage, 'desktop-ui-tests.exe');
        await run('compile-desktop-ui-tests', cl, [...desktopCommon, '/Fo' + path.join(obj, 'desktop-ui-tests.obj'), path.join(desktopSource, 'ui_tests.cpp'), ...desktopObjects.slice(0, 3), '/Fe' + uiTests, ...desktopLibs, 'psapi.lib']);
        const uiWorkspace = await safeDirectory(stage, path.join(stage, 'desktop-ui-workspace'));
        await fs.copyFile(path.join(project, 'examples', 'WelcomeBack.plugin.js'), path.join(uiWorkspace, 'WelcomeBack.plugin.js'));
        await fs.cp(path.join(project, 'plugins', 'spotify-controls-js', 'upstream'),
          path.join(uiWorkspace, 'original player'), { recursive: true });
        const uiResult = await run('test-desktop-window-controls', uiTests, [path.join(stageDist, 'betterphoenix.exe'), uiWorkspace], [0], 35000);
        if (!uiResult.stdout.includes('PASS')) throw new Error('Desktop UI tests did not report PASS; inspect the retained log.');
        receipt.checks.push({ name: 'desktop-window-controls', passed: true });
        await safeFile(output, path.join(output, 'desktop-ui-tests.exe'));
        await fs.copyFile(uiTests, path.join(output, 'desktop-ui-tests.exe'));
        const upgrade = path.join(stage, 'upgrade-probe.exe');
        await run('compile-upgrade-probe', cl, [...desktopCommon, '/Fo' + path.join(obj, 'upgrade-probe.obj'),
          path.join(desktopSource, 'upgrade_probe.cpp'), desktopObjects[2], '/Fe' + upgrade, ...desktopLibs]);
        await safeFile(output, path.join(output, 'upgrade-probe.exe'));
        await fs.copyFile(upgrade, path.join(output, 'upgrade-probe.exe'));
      }
    }
    if (config.test) {
      const nativeTest = path.join(stage, 'test-themes.exe');
      await run('compile-native-tests', cl, [...common, '/Fo' + path.join(obj, 'test-themes.obj'), path.join(vendor, 'tests', 'test_themes.cpp'), '/Fe' + nativeTest, 'dwrite.lib', 'ole32.lib']);
      for (const mode of ['cjk_fallback', 'all', 'custom_file']) {
        const result = await run('test-' + mode, nativeTest, [dll, mode], [0], 30000);
        if (!result.stdout.includes('PASS: ' + mode)) throw new Error('Native test ' + mode + ' did not report PASS.');
        receipt.checks.push({ name: mode, passed: true });
      }
      await run('test-launcher-help', launcher, ['--help'], [0], 10000);
      const fixtures = await safeDirectory(stage, path.join(stage, 'launcher validation with spaces'));
      const data = await safeDirectory(stage, path.join(fixtures, 'data'));
      await safeDirectory(stage, path.join(data, 'themes'));
      await fs.writeFile(path.join(data, 'config.json'), JSON.stringify({ active_theme: '', use_sunbird: false, auto_update_sunbird: false }));
      async function check(name, target, expected, message) {
        const result = await run(name, launcher, ['--discord-path', target, '--data-dir', data, '--dry-run'], [expected], 10000);
        if (!message.test(result.stdout + result.stderr)) throw new Error(name + ' returned an unexpected diagnostic; inspect its log.');
        receipt.checks.push({ name, passed: true });
      }
      await check('test-dry-run-format-only', launcher, 0, /No process started or modified/);
      await check('test-missing-executable', path.join(fixtures, 'missing.exe'), 1, /existing absolute x64 executable/);
      for (const [name, markers, pattern] of [['electron', ['v8_context_snapshot.bin'], /installation is Electron/], ['bootstrap', ['installer.db', 'Update.exe'], /updater\/bootstrap/]]) {
        const folder = await safeDirectory(stage, path.join(fixtures, name));
        const target = path.join(folder, 'Discord.exe'); await fs.copyFile(launcher, target);
        for (const marker of markers) await fs.writeFile(path.join(folder, marker), 'fixture');
        await check('test-reject-' + name, target, 1, pattern);
      }
      await run('test-reject-unknown-option', launcher, ['--unknown-option', '--dry-run'], [1], 10000);
      receipt.checks.push({ name: 'launcher-help-and-unknown-option', passed: true });
      console.log('Native tests passed: 3 parser/config/font modes and launcher validation guards.');
      const surfaceTest = path.join(stage, 'test-plugin-surfaces.exe');
      await run('compile-plugin-surfaces', cl, [...common, '/Fo' + path.join(obj, 'test-plugin-surfaces.obj'),
        path.join(vendor, 'tests', 'test_plugin_surfaces.cpp'), '/Fe' + surfaceTest,
        'user32.lib', 'ole32.lib', 'shell32.lib', 'd3d11.lib', 'dxgi.lib', 'windowscodecs.lib', 'd3dcompiler.lib']);
      for (const mode of ['warp', 'hardware']) {
        const name = 'plugin-pixel-readback-' + mode;
        const testDir = await safeDirectory(stage, path.join(stage, name));
        const probe = await run(name, surfaceTest, [testDir, mode], mode === 'warp' ? [0] : [0, 77], 30000);
        if (probe.stdout.startsWith('UNTESTED')) {
          receipt.untested ??= [];
          receipt.untested.push({ name, reason: probe.stdout.trim() });
        } else {
          if (!probe.stdout.startsWith('PASS plugin surfaces')) throw new Error('Missing GPU readback result');
          receipt.checks.push({ name, passed: true, mode });
        }
      }
      const wallpaperTest = path.join(stage, 'test-wallpaper-composition.exe');
      await run('compile-wallpaper-composition', cl, [...common, '/Fo' + path.join(obj, 'test-wallpaper-composition.obj'),
        path.join(vendor, 'tests', 'test_wallpaper_composition.cpp'), '/Fe' + wallpaperTest,
        'user32.lib', 'ole32.lib', 'dcomp.lib', 'd3d11.lib', 'dxgi.lib', 'windowscodecs.lib', 'd3dcompiler.lib']);
      for (const mode of ['warp', 'hardware']) {
        const name = 'wallpaper-composition-' + mode;
        const testDir = await safeDirectory(stage, path.join(stage, name));
        const probe = await run(name, wallpaperTest, [testDir, mode], mode === 'warp' ? [0] : [0, 77], 30000);
        if (probe.stdout.startsWith('UNTESTED')) {
          receipt.untested ??= [];
          receipt.untested.push({ name, reason: probe.stdout.trim() });
        } else {
          const match = /^PASS wallpaper composition: (\d+) samples,/.exec(probe.stdout);
          if (!match || Number(match[1]) < 15000) throw new Error('Missing wallpaper composition readback');
          receipt.checks.push({ name, passed: true, mode, samples: Number(match[1]) });
        }
      }
      const controlSource = path.join(vendor, 'tests', 'test_theme_controls.cpp');
      if (await exists(controlSource)) {
        const controls = path.join(stage, 'test-theme-controls.exe');
        await run('compile-theme-control-tests', cl, [...common, '/Fo' + path.join(obj, 'test-theme-controls.obj'), controlSource, '/Fe' + controls, 'user32.lib', 'ole32.lib', 'shell32.lib', 'd3d11.lib', 'dwrite.lib', 'dxgi.lib', 'windowscodecs.lib', 'd3dcompiler.lib']);
        await run('test-theme-control-contract', controls, [await safeDirectory(stage, path.join(stage, 'control-test-workspace'))], [0], 30000);
        receipt.checks.push({ name: 'theme-control-contract', passed: true });
      }
    }
    if (config.desktop) {
      const version = JSON.parse(await fs.readFile(path.join(project, 'package.json'), 'utf8')).version;
      const files = [];
      for (const name of publishNames) files.push({ path: name, asset: name, bytes: (await fs.stat(path.join(stageDist, name))).size, sha256: await hash(path.join(stageDist, name)) });
      await fs.writeFile(path.join(stageDist, 'betterphoenix-update.json'), JSON.stringify({ schemaVersion: 1, version, platform: 'windows-x64', files }, null, 2) + '\n');
      publishNames.push('betterphoenix-update.json');
    }
    await writableArtifacts();
    const finalThemes = await safeDirectory(output, path.join(dist, 'themes'));
    for (const name of publishNames) {
      const target = path.join(dist, name); await safeFile(output, target);
      try { await fs.copyFile(path.join(stageDist, name), target); }
      catch (error) { throw new Error('Cannot publish native artifact ' + target + ' (' + error.code + '). It may be in use; choose another --out-dir or quit the selected client before rebuilding this destination.'); }
      receipt.artifacts.push({ name, bytes: (await fs.stat(target)).size, sha256: await hash(target) });
    }
    for (const name of await fs.readdir(themeDir)) {
      const target = path.join(finalThemes, name); await safeFile(output, target); await fs.copyFile(path.join(themeDir, name), target);
      receipt.artifacts.push({ name: path.join('themes', name), bytes: (await fs.stat(target)).size, sha256: await hash(target) });
    }
    if (config.desktop) {
      const pluginSource = path.join(stageDist, 'plugins', 'oneko');
      const pluginTarget = await safeDirectory(output, path.join(dist, 'plugins', 'oneko'));
      for (const name of ['plugin.json', 'oneko.dll']) {
        const target = path.join(pluginTarget, name); await safeFile(output, target);
        await fs.copyFile(path.join(pluginSource, name), target);
        receipt.artifacts.push({ name: path.join('plugins', 'oneko', name), bytes: (await fs.stat(target)).size, sha256: await hash(target) });
      }
      const onekoJsSource = path.join(stageDist, 'plugins', 'oneko-js');
      const onekoJsTarget = await safeDirectory(output, path.join(dist, 'plugins', 'oneko-js'));
      const onekoJsAssetsTarget = await safeDirectory(output, path.join(onekoJsTarget, 'assets'));
      for (const rel of ['plugin.json', 'assets/oneko-original.js', 'assets/oneko.gif', 'assets/oneko-LICENSE.txt']) {
        const target = path.join(onekoJsTarget, rel); await safeFile(output, target);
        await fs.copyFile(path.join(onekoJsSource, rel), target);
        receipt.artifacts.push({ name: path.join('plugins', 'oneko-js', rel), bytes: (await fs.stat(target)).size, sha256: await hash(target) });
      }
    }
    receipt.sourceManifestSha256 = await hash(path.join(vendor, 'SOURCE.json'));
    receipt.status = 'passed';
    console.log('Built native artifacts: ' + dist);
  } catch (error) {
    receipt.status = 'failed'; receipt.error = error.message;
    throw error;
  } finally {
    receipt.finishedAtUtc = new Date().toISOString();
    if (stage && receipt.status !== 'passed') receipt.failedStaging = path.relative(output, stage);
    // Keep each attempt, and retain the last good artifact receipt after a failed rebuild.
    await writeJson(output, path.join(logs, 'receipt.json'), receipt);
    const previousReceipt = await fs.readFile(receiptPath, 'utf8').then(JSON.parse).catch(() => null);
    if (receipt.status === 'passed' || previousReceipt?.status !== 'passed') await writeJson(output, receiptPath, receipt);
    if (stage && receipt.status === 'passed') {
      const actual = await fs.realpath(stage);
      if (!within(output, actual) || actual === output) throw new Error('Refusing cleanup outside the verified staging directory.');
      await fs.rm(actual, { recursive: true, force: true });
    }
    const actualTemp = await fs.realpath(temp);
    if (!within(output, actualTemp) || actualTemp === output) throw new Error('Refusing cleanup outside verified build temporary files.');
    await fs.rm(actualTemp, { recursive: true, force: true });
  }
}

try {
  const config = options(process.argv.slice(2));
  if (config.help) console.log(help);
  else await build(config);
} catch (error) {
  console.error('BetterPhoenix native build: ' + error.message);
  process.exitCode = 1;
}
