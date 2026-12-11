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
  fetch/XHR, CSS theme injection: designed/documented, not implemented.
- No measurement vs "ordinary native Phoenix" baseline yet (only absolute
  adapter overhead above); frame/render overhead under the real client pending.
- TS packages: runtime is JS-only; TS must be precompiled or a TS loader added.

## Next actions

1. Attach the adapter to the real Phoenix client window and re-measure
   overhead in situ (keep isolated until this checkpoint's binary is trusted).
2. Extend compatibility surface per COMPAT_COVERAGE.md priority order.
3. Keep the C++ Oneko strictly as a parity fixture; never as the claim.