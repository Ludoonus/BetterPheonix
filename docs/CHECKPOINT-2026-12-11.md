# Checkpoint 2026-12-11 — Shared compatibility adapter: vertical slice GREEN

Status: **ACTIVE — adapter slice implemented, built and live-verified in isolation.**
Operator validation of the daily engine is complete; no approvals pending.

## What is now true (verified, with real exit codes)

- **Runtime route**: QuickJS-NG v0.18.0 amalgamated embedding distribution
  (`vendor/quickjs-ng/`, pinned release zip SHA-256
  `6c05066a6b62b483e2ba0f83d7a16688c6958182b214bfd693529434cef84a9e`,
  per-file manifest in `vendor/quickjs-ng/HASHES-SHA256.txt`, upstream LICENSE
  retained and published as `LICENSE-QuickJS-NG.txt`). This replaces the
  Bellard QuickJS + POSIX-shim experiment (kept on disk at `vendor/quickjs/`,
  unused by the build). QuickJS-NG documents VS2022+/Clang/CMake Windows
  support (`.local/research/quickjs-ng-windows-support.txt`).
- **Compiler configuration (ABI-consistent)**: `quickjs-amalgam.c` compiles
  with clang-cl 22.1.8 `/MT /std:c11` (MSVC 14.44 defines
  `__STDC_NO_ATOMICS__` under `/std:c11`, so the documented Clang route is
  used for this one unit); everything else compiles with MSVC 14.44 `/MT`.
  Both use the same static MSVC CRT and the C ABI — one linkage domain.
- **Build**: `node scripts/build-native.mjs --desktop --test --out-dir
  build/native/adapter` → EXIT=0. All 16 checks pass, including:
  - `oneko-engine-parity` (pinned reference fixture),
  - `oneko-differential-parity` (80 ticks, original JS stub vs native),
  - `oneko-js-live-adapter` — NEW gate: the ORIGINAL oneko.js runs through
    the shared adapter via the real `PluginHost`, 3 s message loop, then
    start/stop/cleanup is asserted. Measured: `cpu_ms=0` over the 3 s window,
    `working_set_delta_kb=160`.
- **Crash history (resolved, not suppressed)**: monitoring observed RC139 in
  earlier isolated live-test binaries. Root causes were in the harness, not
  the adapter: (1) `GetProcessTimes` called with a null exit-time pointer;
  (2) WIC sprite decode required COM initialization on the test thread.
  Exact current binary retained at `build/native/adapter/oneko-js-live-tests.exe`
  (SHA-256 `9b678d6ff96d7d550a7ca0d109839180523470480510f1f1b8eb0211ee09eba9`):
  5/5 plain runs RC=0 and one cdb (Windows SDK debugger) run with no
  exception, stack clean. Logs: `.local/tmp/live-run-*.log`,
  `.local/tmp/cdb-live.log`, hashes in `.local/tmp/live-exe-hashes.txt`.
- **Isolation**: the adapter is verified only against a dummy client window;
  it has NOT been attached to the real Discord Phoenix client yet.

## Remaining honest gaps (unchanged in docs/COMPAT_COVERAGE.md)

- BdApi/Vencord module resolution, full DOM, React, IPC, Node built-ins,
  fetch/XHR: designed/documented, not implemented; access throws an
  actionable TypeError instead of faking success.
- CSS themes: validation only (validator classifies at-rules against the
  native route); applying validated mappings to native styling is future work.
- No measurement vs "ordinary native Phoenix" baseline yet (only absolute
  adapter overhead above); frame/render overhead under the real client pending.
- TS packages: runtime is JS-only; TS must be precompiled or a TS loader added.

## 2026-12-11 later: crash fixed + shared adapter scope

- The RC139/0xC0000005 live-test crash was fixed at the root: `element.style`
  was stored without `JS_DupValue`, so a plugin whose element was not retained
  by a closure got GC'd and the tick path dereferenced freed memory (cdb stack:
  `tick -> readStyleString -> JS_GetPropertyStr`, `mov r8d,[rax+0x18]` with
  rax=0). Fixed with proper ownership + `JS_IsObject` guard + full release in
  `stop()`. Live gate now also proves two-runtime isolation, failed-start
  cleanup, observable tick/frame counters. Retained binaries:
  `build/native/adapter/oneko-js-live-tests.exe` and `bd-package-tests.exe`
  (current hashes in the build receipt; 3/3 stable runs each).
- Honest metrics: `cpu_ms` is now real kernel+user CPU time from
  GetProcessTimes (16ms over a 3s tick window); working set reported as
  baseline / after-start / steady / after-stop single-instant samples.
- Shared adapter, no Oneko-specific loader: the scanner discovers ordinary
  BD/Vencord packages (`manifest.json` + `index.js`); the runtime provides
  `console.*`, `setTimeout/setInterval/clear*` on the 100ms message-queue
  tick, in-memory `localStorage`, and throws actionable errors for
  `BdApi/Vencord/require/exports/module`. Retained original Vencord
  TypeScript source fails honestly. New gate: `bd-package-discovery`.
- Theme CSS: `scripts/validate-theme-css.mjs` classifies at-rules against the
  native route with actionable messages; `scripts/extract-theme-palette.mjs`
  maps declared region colors onto the native theme contract with a coverage
  report; fixture gate `theme-palette-extractor` (8/8 slots). The user's real
  themes are reported into the receipt (quickCss empty; system24 honestly
  rejected: remote @import). Both are reported, not modified.
- BdApi.DataStore (get/set/delete) implemented per runtime; every other BdApi
  member throws an actionable TypeError. Gate extended in `bd-package-tests`.
- Classic BD plugin contract: `module.exports = { start, stop }` is detected
  after evaluation and invoked by the host (start after eval, stop before
  teardown); a throwing start fails the plugin with the original JS error.
  The `exports` global alias is intentionally NOT exposed (a second writable
  binding confused QuickJS GC ownership); use `module.exports`.
- Full build `node scripts/build-native.mjs --desktop --test` EXIT=0 with all
  gates green. Adapter remains isolated from the real Discord client.

## Visual proof (added after checkpoint)

Screenshot proof of actual on-screen behavior, not counters: `adapter-demo.exe`
runs the original oneko.js + original sprite through the shared runtime and
keeps the layered overlay on screen for a bounded window. Capturing the desktop
mid-run exposed two real bugs the counter-based gates could not see: the
overlay window lacked `WS_VISIBLE`, and the WIC GIF decode returned palette
indices (alpha always 0). Both fixed; `overlayVisible()` is now a gate
assertion in `oneko-js-live`. Proof captures (full desktop + 4x crop of the
sprite at its probed window rect) retained in the session image cache.

## Next actions

1. Attach the adapter to the real Phoenix client window and re-measure
   overhead in situ (keep isolated until this checkpoint's binary is trusted).
2. Extend compatibility surface per COMPAT_COVERAGE.md priority order
   (theme application pipeline, then BdApi surfaces plugins actually need).
3. Keep the C++ Oneko strictly as a parity fixture; never as the claim.