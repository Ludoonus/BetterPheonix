import { fileURLToPath } from 'node:url';
import path from 'node:path';
import { readFile, stat } from 'node:fs/promises';
import { spawn } from 'node:child_process';
import { createStudioServer } from '../src/server.mjs';
import { loadTheme, saveTheme, exportTheme } from '../src/storage.mjs';
import { inspectClients, saveInspection, classifyExecutable } from '../src/inspect.mjs';
import { validateTheme } from '../src/theme.mjs';

const root = fileURLToPath(new URL('../', import.meta.url));
const [command = 'help', ...args] = process.argv.slice(2);
function option(name) {
  const index = args.indexOf(name);
  if (index < 0) return undefined;
  if (!args[index + 1] || args[index + 1].startsWith('--')) throw new Error(`${name} requires a value.`);
  return args[index + 1];
}

try {
  if (command === 'desktop') {
    if (process.platform !== 'win32') throw new Error('The native desktop manager currently requires Windows x64.');
    const executable = path.join(root, 'build/desktop/dist/betterphoenix.exe');
    await stat(executable).catch(() => { throw new Error('Build the native desktop manager with npm run build:desktop first.'); });
    const child = spawn(executable, ['--workspace', root, ...args], { cwd: root, stdio: 'ignore', detached: true, windowsHide: false });
    await new Promise((resolve, reject) => { child.once('spawn', resolve); child.once('error', reject); });
    child.unref();
    console.log('Opened BetterPhoenix desktop. The app runs without a browser or local web server.');
  } else if (command === 'studio') {
    const port = Number(option('--port') ?? process.env.BETTERPHOENIX_PORT ?? 4317);
    if (!Number.isInteger(port) || port < 0 || port > 65535) throw new Error('Port must be an integer between 0 and 65535.');
    const { server, origin } = await createStudioServer({ projectRoot: root, port });
    console.log(`BetterPhoenix theme studio: ${origin}\nLocal preview. Save prepares the native theme; use the launch command to run Phoenix.`);
    for (const signal of ['SIGINT', 'SIGTERM']) process.once(signal, () => server.close(() => process.exit(0)));
  } else if (command === 'inspect') {
    const report = await inspectClients({ explicitPath: option('--client') });
    const receipt = await saveInspection(root, report);
    console.log(JSON.stringify({ ...report, receipt }, null, 2));
    if (report.errors.length) process.exitCode = 1;
  } else if (command === 'export' || command === 'validate') {
    const file = option('--theme');
    const theme = file ? validateTheme(JSON.parse(await readFile(path.resolve(file), 'utf8'))) : await loadTheme(root);
    if (command === 'validate') console.log(`Valid theme: ${theme.name}`);
    else console.log(JSON.stringify(await exportTheme(root, theme), null, 2));
  } else if (command === 'launch') {
    const client = option('--client');
    if (!client || !path.isAbsolute(client)) throw new Error('Provide --client with the absolute path to your enabled native Phoenix executable. Run inspect first.');
    const candidate = await classifyExecutable(client);
    if (candidate.kind === 'bootstrap') throw new Error('This is the Discord installation bootstrap. Use the Discord.exe inside its phoenix-* directory.');
    if (candidate.kind === 'electron') throw new Error('This is the Electron client. Enable Phoenix in Discord settings, restart, then run inspect again.');
    if (candidate.machine !== 'x64') throw new Error('The initial renderer supports Windows x64 only.');
    if (process.platform !== 'win32') throw new Error('Native launch currently requires Windows.');
    const launcher = path.join(root, 'build/native/dist/betterphoenix-native.exe');
    await stat(launcher).catch(() => { throw new Error('Build the native renderer first with npm run build:native.'); });
    await saveTheme(root, await loadTheme(root));
    const launchArgs = ['--discord-path', candidate.path, '--data-dir', path.join(root, '.local/native')];
    if (args.includes('--dry-run')) launchArgs.push('--dry-run');
    const child = spawn(launcher, launchArgs, { cwd: root, stdio: 'inherit', windowsHide: true });
    const code = await new Promise((resolve, reject) => { child.once('error', reject); child.once('exit', resolve); });
    process.exitCode = code ?? 1;
  } else {
    console.log('BetterPhoenix 0.1.0\n\nnode scripts/cli.mjs desktop [--page appearance|background|plugins|client|updates]\nnode scripts/cli.mjs studio [--port 4317] (development prototype)\nnode scripts/cli.mjs inspect [--client C:\\absolute\\Phoenix.exe]\nnode scripts/cli.mjs validate [--theme themes/ember.theme.json]\nnode scripts/cli.mjs export [--theme themes/ember.theme.json]\nnode scripts/cli.mjs launch --client C:\\absolute\\Phoenix.exe [--dry-run]');
    if (command !== 'help') process.exitCode = 1;
  }
} catch (error) {
  console.error(error.code === 'EADDRINUSE' ? 'Studio port is busy. Use studio --port 4318.' : error.message);
  process.exitCode = 1;
}
