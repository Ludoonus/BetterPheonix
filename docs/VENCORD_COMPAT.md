# Vencord / BetterDiscord Plugin Compatibility (QuickJS runtime)

The [local plugin guide](LOCAL_PLUGINS.md) documents the current QuickJS subset. Track original-file compatibility separately from equivalent behavior provided by a native port. An original script passing a fixture cannot prove that its UI or actions work in Phoenix.

## Verification gates

```
node scripts/build-native.mjs --desktop --test --out-dir build/native/verify-dist2
```

Must exit 0 with:

- The desktop controls test starts two worker processes, forces one test worker to exit and checks recovery and persistence after a manager restart.
- `isolated-plugin-surface` verifies two concurrent fake-window runtimes, exact pixels, sequence numbers, stale-output rejection and cleanup.
- `plugin-pixel-readback-warp` checks atlas clipping, BGRA ordering, state restoration and channel retirement. The hardware test is recorded separately when a GPU is available.
- `test-spotify-js-live-adapter` → `PASS spotify-js-live` (the real
  `spotify-controls-js` React 19 bundle boots, mounts, and stops cleanly)
- `test-spotify-crack-js-live-adapter` → PASS

Plus the repo gates: `npm run check`, `npm run docs:check`, `npm test`.

The Spotify fixtures exercise startup and shutdown. They do not verify media actions.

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