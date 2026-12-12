# Vencord / BetterDiscord Plugin Compatibility (QuickJS runtime)

How original BD/Vencord JS plugins run in the BetterPhoenix native client, and the
pitfalls that took a full session to work out. **Read this before touching
`native/plugins/compat/js_compat.cpp`.**

## The rule

Shipped features must be the ORIGINAL plugin code (the real esbuild/webpack
bundle) running through the shared QuickJS host, rendered inside the Discord
client viewport. Never substitute a native lookalike rewrite. The universal DOM
painter in `js_compat.cpp` is the piece that makes original plugins visible —
build it, don't bypass it.

## Verification gates

```
node scripts/build-native.mjs --desktop --test --out-dir build/native/verify-dist2
```

Must exit 0 with:

- `dom-paint-live` → `dom-paint visible=1` (proves a real DOM element mounted
  and painted through the overlay)
- `test-spotify-js-live-adapter` → `PASS spotify-js-live` (the real
  `spotify-controls-js` React 19 bundle boots, mounts, and stops cleanly)
- `test-spotify-crack-js-live-adapter` → PASS

Plus the repo gates: `npm run check`, `npm run docs:check`, `npm test`.

Bundle rebuilds for the spotify shim need
`VENCORD_ESBUILD_ROOT=C:\Users\Ludoonus\AppData\Local\Temp\vencord-dev`
(esbuild lives there).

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

## DOM painter

`paintDomTree()` is called from `tick()` BEFORE the oneko-sprite early return —
it is independent of the sprite path. It walks `document.body.childNodes` and
paints each host element into the overlay. It currently uses a placeholder
child-count sizing heuristic; real layout is future work.

`debugRun(expr)` evaluates a JS expression in the live runtime and is the probe
hook used by `native/probe/dom_paint_live.cpp`.

## Gate harness

`native/probe/dom_paint_live.cpp` (untracked → committed) probes the runtime
after start and fails unless `dom-paint visible=1`.

## D3D11 compositor surface (in-frame plugin rendering)

The Phoenix client renders with D3D11 and has no Chromium/WebView, so plugin
UI cannot ride an embedded browser. Instead the plugin DOM tree is exported as
a raw surface and composited into the client's own frame by the injected
`phoenix-themes.dll` — the same process and pass the wallpaper uses.

Channel (both directions use the shared `--data-dir`, i.e. the workspace's
`.local/native` directory, which the launcher exports as `PHOENIX_THEMES_HOME`):

- Host → DLL: `plugin-surface.bgra` (straight-alpha BGRA, top-down) plus
  `plugin-surface.json` (`{"w":N,"h":N,"x":N,"y":N,"seq":N}`). Written only
  when pixels change; written atomically via `.tmp` + `MoveFileExW`.
  `JsCompatRuntime::publishCompositorSurface()` (called from `tick()`) owns
  this; `setSurfaceOutputDir()` enables it (PluginHost sets it for js plugins).
- DLL watcher: `WindowWatcherProc` polls the JSON stamp and calls
  `phoenix_plugin_surface::LoadFromFile(GetBaseDir())` on change.
- DLL draw: `plugin_surface.hpp` uploads the BGRA to an immutable texture and
  draws a rect-mapped quad (alpha blend, `RectCB` NDC) in `HandleClearRtvCommon`
  right after `RenderWallpaperToRtv`, so the plugin UI becomes part of the
  client's rendered frame instead of a separate layered window.

The gate enforces the surface: `dom-paint-live` now also requires
`dom-paint surface=ok` with a non-empty `plugin-surface.bgra`.

Pitfalls: `GetBaseDir()` resolves via `PHOENIX_THEMES_HOME` (set by the
launcher to the data dir), NOT the DLL directory — write/read the surface in
the data dir, never beside the DLL. The surface painter rasterizes via GDI
(`DrawTextW` into a compatible DC), so it must run on the host process thread.