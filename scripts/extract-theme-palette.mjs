// SPDX-License-Identifier: Apache-2.0
import { writeFileSync } from 'node:fs';
import { compilerOptions, compileFile } from './lib/theme-compiler.mjs';

const args = process.argv.slice(2);
try {
  const compiler = compilerOptions(args);
  const [file, option, output] = args;
  if (!file || !/\.css$/i.test(file) || !(args.length === 1 || (args.length === 3 && option === '--out' && output)))
    throw new Error('Usage: extract-theme-palette.mjs [--build-dir directory] theme.css [--out new-file.json]');
  const target = output || file.replace(/\.css$/i, '.native-theme.json');
  const { theme, summary } = compileFile(compiler, file);
  writeFileSync(target, JSON.stringify(theme, null, 2) + '\n', { flag: 'wx' });
  console.log('PASS', file, summary, '– missing colors use Ember defaults. Wrote', target);
} catch (error) {
  console.error(error.message);
  process.exitCode = 1;
}
