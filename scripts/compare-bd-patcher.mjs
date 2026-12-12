// SPDX-License-Identifier: Apache-2.0
// Optional developer check. No upstream implementation ships in the app.
import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { readFile } from 'node:fs/promises';
import { stripTypeScriptTypes } from 'node:module';
import { runInNewContext } from 'node:vm';

const revision = '8ee45aefd439a83264c0c1884bf4c55a88ee0375';
async function reference(folder, digest) {
  const url = 'https://raw.githubusercontent.com/BetterDiscord/BetterDiscord/' + revision +
    '/src/betterdiscord/' + folder + '/patcher.ts';
  const response = await fetch(url, { signal: AbortSignal.timeout(15000), redirect: 'error' });
  assert.ok(response.ok, url + ' returned ' + response.status);
  const bytes = Buffer.from(await response.arrayBuffer());
  assert.equal(createHash('sha256').update(bytes).digest('hex'), digest, url);
  // Supply only a logger and a test dispatcher. All method handling stays upstream.
  return stripTypeScriptTypes(bytes.toString().replace(/^import .*$/gm, ''));
}
// SHA-256 of each source file at the pinned revision, before TypeScript removal.
const moduleSha256 = '88a211c1db35c39a02cfd4691ff47dd36020f6eb5a8b7be50fdbf6ccf229adfb';
const interfaceSha256 = 'da16d3d0db2d06c08aa1a20c6253da2413330d48fe236045fe191864769c852b';
const core = await reference('modules', moduleSha256);
const api = await reference('api', interfaceSha256);
const referenceSetup = [
  'const Logger = {err() {}};',
  'const MainPatcher = (() => {', core.replace('export default class', 'class'), 'return Patcher; })();',
  api.replace(/export \{Patcher, BoundPatcher\};/, ''),
  'BdApi.Patcher = new Patcher(); function bind(name) { return new BoundPatcher(name); }'
].join('\n');
const local = file => readFile(new URL('../' + file, import.meta.url), 'utf8');
const embedded = await local('native/plugins/compat/patcher.inc');
const nativeSetup = embedded.split('R"PATCH(')[1].split(')PATCH"')[0] +
  '\nBdApi.Patcher = patches.scope(); const bind = patches.scope;';
const fixture = await local('tests/fixtures/bd-package/bd-probe/patcher.js');

const test = String.raw`
const module = {}, notices = [], events = new Map();
const bus = {
    subscribe(key, fn) { events.set(key, fn); },
    unsubscribe(key) { events.delete(key); },
    dispatch(event) { events.get(event.type)?.(event); },
    isDispatching() { return false; }
};
class BdApi {
    constructor(name) {
        this.Patcher = bind(name);
        this.Webpack = { getByKeys: () => bus };
        this.UI = { showToast: text => notices.push(text) };
    }
}
`;
const chains = String.raw`
module.exports.start();
const results = [notices.join()];
for (let mask = 0; mask < 128; mask++) {
    const target = { offset: 8, read(n) { return this.offset + n; } };
    const p = new BdApi("Chain").Patcher;
    if (mask & 1) p.before(target, "read", (_, args) => args[0] *= 3);
    if (mask & 2) p.instead(target, "read", (self, args, next) => {
        const result = next.apply(self, args);
        if (mask & 4) return result + next.call(self, 5);
    });
    if (mask & 8) p.instead(target, "read", (self, args, next) =>
        mask & 16 ? 0 : next.call(self, args[0] + 2));
    if (mask & 32) p.after(target, "read", (_, args, result) => result - args[0]);
    if (mask & 64) p.after(target, "read", () => false);
    results.push(target.read(3));
    p.unpatchAll();
    if (target.read(3) !== 11) throw Error("retained patch");
}
JSON.stringify(results);
`;
function exercise(setup) {
  return JSON.parse(runInNewContext([test, setup, fixture, chains].join('\n'), {},
    { timeout: 3000, contextCodeGeneration: { strings: false, wasm: false } }));
}
const baseline = exercise(referenceSetup);
assert.equal(baseline[0], 'PatcherProbe passed');
assert.deepEqual(exercise(nativeSetup), baseline);
console.log('PASS BetterDiscord Patcher fixture and 128 callback combinations at ' + revision);
