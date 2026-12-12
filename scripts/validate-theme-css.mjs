// SPDX-License-Identifier: Apache-2.0
import { compilerOptions, compileFile } from './lib/theme-compiler.mjs';

const files = process.argv.slice(2);
if (!files.length || (files[0] === '--build-dir' && files.length < 3)) {
  console.error('Usage: validate-theme-css.mjs [--build-dir directory] theme.css [more.css ...]');
  process.exitCode = 2;
} else {
  const compiler = compilerOptions(files);
  for (const file of files) {
    try {
      const result = compileFile(compiler, file);
      if (result.skipped) throw new Error(result.summary);
      console.log('PASS', file, result.summary);
    } catch (error) {
      console.error('FAIL', file, error.message);
      process.exitCode = 1;
    }
  }
}
