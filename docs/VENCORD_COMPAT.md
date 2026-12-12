# Vencord / BetterDiscord Plugin Compatibility (QuickJS runtime)

The [local plugin guide](LOCAL_PLUGINS.md) documents the current QuickJS subset. Verify the original entry point, UI, styles and event paths against the [compatibility requirements](../PLAN.md#what-counts-as-compatible). Native replacements receive no credit. An original script passing a fixture cannot prove that its UI or actions work in Phoenix.

## Verification gates

```
node scripts/build-native.mjs --desktop --test --out-dir build/native/verify-dist2
```

Must exit 0 with:

- The desktop controls test starts two worker processes, forces one test worker to exit and checks recovery and persistence after a manager restart.
- `isolated-plugin-surface` verifies two concurrent fake-window runtimes, exact pixels, sequence numbers, stale-output rejection and cleanup.
- `plugin-pixel-readback-warp` checks atlas clipping, BGRA ordering, state restoration and channel retirement. The hardware test is recorded separately when a GPU is available.
- `verify-vencord-fixtures` compares each bundle's recorded source hashes with the complete adjacent upstream folder. This detects stale inputs. Rebuild and compare the generated files to check the bundle itself.
- `test-spotify-js-live-adapter` exercises the original SpotifyControls React component, imported CSS, SVG buttons, state changes, actions and teardown in QuickJS. The test injects events into the tree.
- `test-spotify-crack-js-live-adapter` must report `PASS unsupported-webpack-patches`. This checks that the host rejects the package and gives it no compatibility credit.

Run `npm run check`, `npm run docs:check` and `npm test` as well.

### Reproduce the development fixtures

From the repo root in PowerShell, use a separate local directory for the build dependencies.

```powershell
$tools = Join-Path $PWD ".local/vencord-build"
npm install --prefix $tools --ignore-scripts --no-audit --no-fund --no-save react@19.2.0 react-reconciler@0.33.0 scheduler@0.27.0 esbuild@0.25.11
node scripts/build-vencord-bundle.mjs --esbuild-root $tools --plugin spotify-controls-js
node scripts/build-vencord-bundle.mjs --esbuild-root $tools --plugin spotify-crack-js
node scripts/verify-vencord-fixtures.mjs
git diff --exit-code -- plugins/spotify-controls-js/bundle plugins/spotify-crack-js/bundle
```

For a different source directory, use `--source <directory> --out <file.js>`. The bundler resolves a limited set of Vencord imports from `native/plugins/compat/vencord`. New imports may require shared host support. This developer workflow still requires a build step.

After the native test build above, run the following in an interactive Windows session with media controls available.

```powershell
$bundle = (Resolve-Path plugins/spotify-controls-js/bundle/spotify-controls-js-bundle.js).Path
./build/native/verify-dist2/music-tests.exe --live $bundle
```

The live probe publishes its own silent Windows media session and checks metadata, cover art, pause, seek, play and cleanup. It calls the original component handlers programmatically. The account row is a test mount. Layout, CSS paint, pointer input, visual parity and a live Spotify session still need separate verification. The portable app excludes these two development bundles.

## QuickJS reference-counting rules (the bug that bit us)

The fatal assertion was `JS_REF_COUNT(p) > 0` in `gc_decref_child`
(quickjs-amalgam.c) during `JS_FreeContext`. Root cause: **a value stored into a
QuickJS object without `JS_DupValue`**. The property holds a raw pointer with no
refcount behind it, so the GC's decref pass drives the object to 0 via one path
and then trips over it via the second.

```c
// WRONG — self-reference with no counted ref:
JS_SetPropertyStr(ctx, obj, "port2", obj);

// RIGHT:
JS_SetPropertyStr(ctx, obj, "port2", JS_DupValue(ctx, obj));
```

`JS_SetPropertyStr`/`JS_SetPropertyUint32` CONSUME the value you pass — it does
not dup for you. Every value that will outlive the call site (stored into an
object, an array slot, a prototype, a global) must be `JS_DupValue`d first, or
be a freshly created value with exactly one reference handed over.

Other API notes that cost time:

- `JS_ExecutePendingJob(rt, &ctx)` sets `*pctx = NULL` when the job list is
  empty. Never pass `&i->context` directly — copy to a local first.
- `stop()` must keep its explicit frees (windowListeners, timers, raf, mouse,
  element, style, classListOwners, lifecycle, global). Skipping them trips
  `assert(list_empty(&rt->gc_obj_list))` in `JS_FreeRuntime`.
- `JS_TAG_OBJECT == -1`; all refcounted tags are negative.
- Debug prints must go to **stderr** — stdout is buffered and lost when the
  process aborts on an assert.
- `document.body.appendChild` must use the real `bpElementAppendChild`. The old
  no-op stub silently dropped React's host node: spotify "passed" but nothing
  ever mounted (`hosts=0`, `dom-paint visible=0`).

## Native layers

The manager displays noninteractive visuals in passive, client-bound Windows layers. Sprite packages reuse a 32 × 32 bitmap. Text packages with the overlay capability use 320-pixel-wide rows. The host skips painting when no JavaScript ran and the viewport stayed the same. A changed row only updates the displayed bitmap when pixels differ. Disabling a package destroys its layer. Neither path sends animation frames to disk.

Text layout is limited to 2,048 nodes, 48 levels and 2,048 pixels of height. Oversized panels are hidden when they cannot fit the window. Multiple text panels share a fixed origin and can overlap. The [live checks](IMPLEMENTATION_STATUS.md) cover Oneko and the [Local clock](LOCAL_PLUGINS.md) fixture.

## Optional D3D11 surface test path

The renderer still has a file-based path for isolated compositor experiments. In a real Phoenix session a text row on this path could remain invisible until a redraw, then persist after disable. The manager no longer enables this output for its JS packages.

Channel (both directions use the shared `--data-dir`, i.e. the workspace's
`.local/native` directory, which the launcher exports as `PHOENIX_THEMES_HOME`):

- Host → DLL: one channel per explicitly configured test surface — `plugin-surface-<id>.bgra` (straight-alpha
  BGRA, top-down) plus `plugin-surface-<id>.json` (`{"w":N,"h":N,"x":N,"y":N,"seq":N}`);
  the default channel is `plugin-surface.*`. Updated when pixels, dimensions or placement change,
  replacing each file individually via `.tmp` + `MoveFileExW`.
  `JsCompatRuntime::publishCompositorSurface()` (called from `tick()`) owns
  this. Probes opt in via `setSurfaceOutputDir()` and `setSurfaceName()`.
- The watcher tracks changes across channels, including removal of the last one. The renderer reuses textures and clips plugin quads to the current composition update. Swapchains use the completed frame before presentation. Clear calls do not draw plugin UI.
- A surface update has no independent proof of visibility. Confirm the intended client, build and window before claiming in-client support.

Pitfalls: `GetBaseDir()` resolves via `PHOENIX_THEMES_HOME` (set by the
launcher to the data dir), NOT the DLL directory — write/read the surface in
the data dir, never beside the DLL. The surface painter rasterizes via GDI
(`DrawTextW` into a compatible DC), so it must run on the host process thread.