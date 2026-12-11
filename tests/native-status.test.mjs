// SPDX-License-Identifier: Apache-2.0
import test from 'node:test';
import assert from 'node:assert/strict';
import { mkdir, mkdtemp, writeFile, realpath, rm } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { readNativeStatus } from '../src/native-status.mjs';

const root = fileURLToPath(new URL('../', import.meta.url));
test('only a live presented receipt for the exact saved revision reports applied', async t => {
  const base = path.join(root, '.local/tmp'); await mkdir(base, { recursive: true });
  const dir = await mkdtemp(path.join(base, 'native-status-'));
  t.after(async () => {
    const target = await realpath(dir), allowed = await realpath(base), relative = path.relative(allowed, target);
    assert.ok(relative && !relative.startsWith('..') && !path.isAbsolute(relative));
    await rm(target, { recursive: true, force: true });
  });
  const data = path.join(dir, '.local/native'); await mkdir(data, { recursive: true });
  await writeFile(path.join(data, 'config.json'), JSON.stringify({ betterphoenix_revision: 'saved-revision' }));
  const options = { now: 100000, processAlive: pid => pid === 123 };
  assert.equal((await readNativeStatus(dir, options)).connected, false);
  const receipt = { schemaVersion: 1, sessionId: 'session', pid: 123, heartbeatUnixMs: 100000, revision: 'saved-revision', phase: 'parsed' };
  const publish = value => writeFile(path.join(data, 'status.json'), JSON.stringify(value));
  await publish(receipt); assert.equal((await readNativeStatus(dir, options)).presented, false);
  await publish({ ...receipt, phase: 'resources-ready' }); assert.equal((await readNativeStatus(dir, options)).presented, false);
  await publish({ ...receipt, phase: 'presented' }); assert.equal((await readNativeStatus(dir, options)).presented, true);
  await publish({ ...receipt, phase: 'presented', revision: 'older-revision' }); assert.equal((await readNativeStatus(dir, options)).phase, 'applying');
  await publish({ ...receipt, phase: 'presented', heartbeatUnixMs: 90000 }); assert.equal((await readNativeStatus(dir, options)).connected, false);
  await publish({ ...receipt, phase: 'presented', heartbeatUnixMs: 103000 }); assert.equal((await readNativeStatus(dir, options)).connected, false);
  await publish({ ...receipt, phase: 'presented', pid: 999 }); assert.equal((await readNativeStatus(dir, options)).connected, false);
  await publish({ ...receipt, phase: 'error', message: 'Image decode failed' });
  const rejected = await readNativeStatus(dir, options); assert.equal(rejected.phase, 'error'); assert.equal(rejected.presented, false); assert.equal(rejected.message, 'Image decode failed');
  await writeFile(path.join(data, 'status.json'), 'corrupt'); assert.equal((await readNativeStatus(dir, options)).connected, false);
});
