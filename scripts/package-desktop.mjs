// SPDX-License-Identifier: Apache-2.0
import { packageDesktop } from './lib/release.mjs';
const args = process.argv.slice(2);
function option(name) {
  const index = args.indexOf(name);
  if (index < 0) return undefined;
  if (!args[index + 1] || args[index + 1].startsWith('--')) throw new Error(name + ' requires a value.');
  return args[index + 1];
}
const result = await packageDesktop({ directory: option('--dist'), output: option('--out-dir') });
console.log('Packaged BetterPhoenix ' + result.receipt.version + ': ' + result.archive + '\nSHA-256: ' + result.receipt.sha256 + '\nChecksums: ' + result.checksums);
