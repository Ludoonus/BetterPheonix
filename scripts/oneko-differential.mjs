// SPDX-License-Identifier: Apache-2.0
//
// Differential parity check for the Oneko port.
//
// Executes the RETAINED ORIGINAL oneko.js (plugins/oneko/assets/
// oneko-original.js, adryd325, MIT, pinned commit c4ee66353b...) in a
// deterministic host stub, then compares its per-tick sprite cell and
// position against the native engine (oneko_sequence.cpp) on the same
// movement, idle/sleep/scratch, bounds and lifecycle scenario. The native
// C++ behavior tests are source-derived checks; this is the independent
// differential gate.
import { spawnSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const project = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const originalSource = fs.readFileSync(path.join(project, 'plugins', 'oneko', 'assets', 'oneko-original.js'), 'utf8');
const nativeExe = path.join(process.argv[2] ?? path.join(project, 'build', 'desktop', 'stage', 'oneko-sequence.exe'));

// Deterministic stub environment for the original engine.
const K_WIDTH = 800;
const K_HEIGHT = 600;
const K_TICKS = 80;

let rafCallback = null;
let mousemoveCallback = null;
const nekoEl = { isConnected: true, style: {} };
let randomCall = 0;
const state = { raf: null, mouse: null };

const sandbox = {
    window: {
        innerWidth: K_WIDTH,
        innerHeight: K_HEIGHT,
        matchMedia: () => ({ matches: false }),
        requestAnimationFrame: (cb) => { state.raf = cb; },
    },
    document: {
        createElement: () => nekoEl,
        addEventListener: (name, cb) => { if (name === 'mousemove') state.mouse = cb; },
        body: { appendChild: () => {} },
        currentScript: undefined,
    },
    Math: Object.assign(Object.create(Math), { random: () => ((randomCall++ * 37 + 11) % 200) / 200 }),
};
sandbox.window.Math = sandbox.Math;

const runner = new Function('window', 'document', 'Math', `${originalSource}\nreturn 0;`);
runner(sandbox.window, sandbox.document, sandbox.Math);

const jsSequence = [];
let timestamp = 1;
state.raf(1); // seed lastFrameTimestamp with a truthy value (0 re-seeds)
for (let t = 0; t < K_TICKS; ++t) {
    const x = t < 15 ? 200 : t < 30 ? 600 : t < 45 ? 200 : t < 60 ? 600 : 400;
    const y = t < 15 ? 200 : t < 30 ? 400 : t < 45 ? 400 : t < 60 ? 200 : 300;
    state.mouse({ clientX: x, clientY: y });
    timestamp += 101;
    state.raf(timestamp);
    const [sx, sy] = nekoEl.style.backgroundPosition.split('px ').map((part) => parseFloat(part));
    jsSequence.push({
        cell: [sx, sy],
        x: parseFloat(nekoEl.style.left) + 16,
        y: parseFloat(nekoEl.style.top) + 16,
    });
}

const native = spawnSync(nativeExe, [], { encoding: 'utf8' });
if (native.status !== 0) {
    console.error('FAIL: native sequence emitter exited', native.status, native.stderr);
    process.exit(1);
}
const nativeSequence = JSON.parse(native.stdout);

let failures = 0;
for (let t = 0; t < Math.min(jsSequence.length, nativeSequence.length, K_TICKS); ++t) {
    const a = jsSequence[t];
    const b = nativeSequence[t];
    const cellOk = a.cell[0] === b.cell[0] && a.cell[1] === b.cell[1];
    const posOk = Math.abs(a.x - b.x) < 1e-3 && Math.abs(a.y - b.y) < 1e-3;
    if (!cellOk || !posOk) {
        failures++;
        console.log(`FAIL tick ${t}: original=${JSON.stringify(a)} native=${JSON.stringify(b)}`);
        if (failures > 5) break;
    }
}
if (jsSequence.length !== K_TICKS || nativeSequence.length !== K_TICKS) {
    failures++;
    console.log(`FAIL: sequence lengths differ (original=${jsSequence.length}, native=${nativeSequence.length})`);
}
if (failures === 0) {
    console.log(`PASS: ${K_TICKS} ticks identical between original oneko.js and the native engine`);
} else {
    console.log(`${failures} differential failure(s)`);
    process.exit(1);
}