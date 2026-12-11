// SPDX-License-Identifier: Apache-2.0
import { version, verifyDistribution } from './lib/release.mjs';
const args = process.argv.slice(2);
function option(name) {
  const index = args.indexOf(name);
  if (index < 0) return undefined;
  if (!args[index + 1] || args[index + 1].startsWith('--')) throw new Error(name + ' requires a value.');
  return args[index + 1];
}
const current = await version(), tag = option('--tag') ?? process.env.GITHUB_REF_NAME;
if (tag !== 'v' + current) throw new Error('Release tag must match package.json: v' + current);
if (args.includes('--dist')) {
  await verifyDistribution(option('--dist'));
  console.log('Verified all eight update assets and manifest for ' + tag + '.');
} else console.log('Verified release version ' + tag + '.');
