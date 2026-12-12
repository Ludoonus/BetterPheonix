// SPDX-License-Identifier: Apache-2.0
import { spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import path from 'node:path';

export function compilerOptions(args) {
  let compiler = fileURLToPath(new URL('../../build/desktop/theme-compiler.exe', import.meta.url));
  if (args[0] === '--build-dir') {
    args.shift();
    compiler = path.resolve(args.shift(), 'theme-compiler.exe');
  }
  return compiler;
}

export function compileFile(compiler, file) {
  const run = spawnSync(compiler, [path.resolve(file)], {
    encoding: 'utf8', windowsHide: true, timeout: 10000
  });
  if (run.error?.code === 'ENOENT') throw new Error('Build the Windows compiler with npm run build:desktop first.');
  if (run.error) throw run.error;
  if (run.status !== 0) throw new Error(run.stderr.trim() || 'Theme compiler failed.');
  const [counts, ...json] = run.stdout.trim().split(/\r?\n/);
  if (!/^[1-8] \d+$/.test(counts)) throw new Error('Invalid theme compiler response.');
  const [mapped, skipped] = counts.split(' ').map(Number);
  const summary = mapped + '/8 colors, ' + skipped + ' skipped' + (skipped ? '. ' + run.stderr.trim() : '');
  return { theme: JSON.parse(json.join('\n')), skipped, summary };
}
