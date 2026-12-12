# Vencord / BetterDiscord Plugin Compatibility (QuickJS runtime)

The [local plugin guide](LOCAL_PLUGINS.md) documents the current QuickJS subset. Verify the original entry point, UI, styles and event paths against the [compatibility requirements](../PLAN.md#what-counts-as-compatible). Native replacements receive no credit. An original script passing a fixture cannot prove that its UI or actions work in Phoenix.

## Source import

For normal use, follow [Install a Vencord plugin](LOCAL_PLUGINS.md#install-a-vencord-plugin). The desktop app embeds the import tools. It runs Sucrase and a module lexer in a short-lived compiler context and validates generated JavaScript without executing the plugin. Activation runs the installed copy in a QuickJS worker. No npm install, network fetch or web renderer is required at runtime.

Supported entries have a literal `definePlugin` name. The importer reads the name and [dependency list](LOCAL_PLUGINS.md#linked-plugins) from the definition using the pinned Sucrase parser. Declared dependencies must be a literal array of IDs. Each ID starts with a letter or digit and may contain ASCII letters, digits, spaces, underscores, dots or hyphens, up to 80 characters. The importer follows static local TS, TSX, JS, JSX and CSS imports, supports `?managed` CSS and a [limited host module list](../scripts/vencord-aliases.mjs). Limits are 96 modules, 1 MiB per source file, 4 MiB total source and 8 MiB compiled. General network requests, dynamic imports, browser-only plugins and arbitrary Webpack patches are unsupported.

The [resource manifest](../scripts/vencord-tools/assets.json) pins two script versions and a shared GIF by URL and SHA-256. The original [Vencord Oneko](../tests/fixtures/bd-package/ts-fixture/index.ts) and [BetterDiscord OnekoPlugin](../tests/fixtures/oneko-betterdiscord/) each fetch their requested version from the offline registry. Other URLs fail. Each wrapper runs its own startup and teardown logic.

### Shared runtime and settings

Imports with `@betterphoenix-host 1` contain the compiled module graph and local resources. The worker loads the current embedded host on activation. Unknown host versions fail before startup. The importer also validates the combined script before saving. The [runtime loader](../native/plugins/compat/vencord_runtime.hpp) recognizes the previous development host by its exact byte length and SHA-256, substituting the current host in memory. Other legacy bundles retain their own runtime.

The [settings API](../native/plugins/compat/vencord/api-Settings.js) reads Vencord [option definitions](https://github.com/Vendicated/Vencord/blob/main/src/utils/types.ts) and implements part of the [settings contract](https://github.com/Vendicated/Vencord/blob/main/src/api/Settings.ts). The original plugin supplies defaults, checks, change handlers and React components. The desktop manager requests visible options from the worker and sends one key and input value back. A response follows validation and a storage flush. No settings polling runs while the page is idle.

- The editor supports switches, single-line strings, numbers, decimal integers including BigInt, and selects. Sliders currently use numeric input with bounds and marker validation.
- Top-level store writes notify `settings.use()` subscribers. Deep mutations, custom component editors, multiline input and arbitrary settings panels remain open. Private values persist when assigned at the top level and JSON serializable.
- Requests and replies must each fit in 65,535 UTF-8 bytes. A timeout or invalid reply reports an unconfirmed change. Reopen settings to check the stored value.
- The desktop test imports an unrelated plugin that declares its own validation, visibility, defaults and React subscription. The original player tests also exercise its previous-track behavior and managed hover stylesheet. The plugin supplies the settings, hover rules, timing and callbacks. The shared renderer interpolates the CSS values.

The [mount adapter](../native/plugins/compat/vencord/mount.js) recognizes one Discord surface, the account panel, by its localization key. It reads the component name and the prop for the original component from a plugin's wrapper replacement. The desktop UI test uses a different method and prop from SpotifyControls and includes an unrelated method that throws if called. The adapter treats the native account row as already present. It cannot supply a React representation of that row, execute arbitrary Webpack replacements or reserve space in the sidebar.

### BetterDiscord rendering

Accessing `BdApi.React` or `BdApi.ReactDOM` starts the [shared renderer](../native/plugins/compat/vencord/betterdiscord.js) in that plugin's worker. The [native test](../native/plugins/compat/bd_package_tests.cpp) mounts a counter, sends a Windows click and checks the new state, CSS pixels, portal, rerender and effect cleanup. It also checks that stopping the plugin releases forgotten roots and styles. This is a test component. Third-party React plugins still need individual checks.

The [plugin tree](../native/plugins/compat/addon_dom.inc) supports basic elements, class lists, simple tag, ID and class queries, child moves and scoped styles. It contains only the plugin's nodes. `Webpack.getModule` and `getByKeys` can resolve the [Flux dispatcher](LOCAL_PLUGINS.md#plugin-events), React and ReactDOM. Looking up the dispatcher by its keys alone does not load the BetterDiscord React renderer. Discord's private modules and document are unavailable.

### BetterDiscord method patches

Use `BdApi.Patcher.before(caller, object, method, callback)` or `new BdApi(caller).Patcher.before(object, method, callback)`. Both forms support `before`, `instead`, `after`, `getPatchesByCaller` and `unpatchAll`. Each successful registration returns a function that removes just that callback. The [fixture](../tests/fixtures/bd-package/bd-probe/patcher.js) shows both forms on prototype methods and the local dispatcher.

A `before` callback can change the argument array. An `instead` callback can call the next handler with `next.apply(receiver, args)`. An `after` callback can replace the result by returning a value other than `undefined`. Call `unpatchAll()` on the bound API in `stop()` to release the caller's callbacks. The host clears remaining registrations during teardown.

The [worker implementation](../native/plugins/compat/patcher.inc) handles up to 4,096 registrations on local JavaScript objects, including the React module and dispatcher returned by supported Webpack lookups. It returns `null` for read-only methods and non-callable data properties. A missing lifecycle method on an extensible object may be supplied temporarily. A plugin must still check whether its target module exists. Other workers, private Discord modules and native Phoenix methods are outside this scope.

The Windows tests check startup, reload, method restoration and independent runtimes. A React test changes button text and CSS class through `createElement`, measures the rendered pixels and checks that removing the patch preserves component state. For an optional comparison, run `node scripts/compare-bd-patcher.mjs` with Node 22.13 or newer and internet access. The script verifies hashes for the [BetterDiscord API](https://github.com/BetterDiscord/BetterDiscord/blob/8ee45aefd439a83264c0c1884bf4c55a88ee0375/src/betterdiscord/api/patcher.ts) and [implementation](https://github.com/BetterDiscord/BetterDiscord/blob/8ee45aefd439a83264c0c1884bf4c55a88ee0375/src/betterdiscord/modules/patcher.ts), supplies a local dispatcher, and compares the fixture and 128 callback combinations in Node. This comparison covers JavaScript semantics only.

### Quick CSS on plugin panels

The [desktop compiler](../native/desktop/quick_css.hpp) produces a native palette and a bounded stylesheet for interactive plugin documents. The [panel compiler](../native/desktop/panel_css.hpp) accepts a subset of class, ID, element, exact attribute, substring attribute, descendant, child, hover and focus selectors. Use `:root` for inherited variables. See the [working example](GETTING_STARTED.md#style-a-plugin-panel).

The renderer supports text and background colors, font size, numeric weights from 100 to 900, dimensions, margins, padding, gap and corner radius. Use hex, RGB or HSL colors and lengths in px, em, rem or percent. Simple variables can use nested fallbacks. Priority, specificity, source order and inline styles affect which declaration wins. The editor accepts up to 128 plugin selectors and 32 KiB of compiled plugin rules per sheet. Complex selectors, arbitrary images, remote imports, full CSS variable semantics and layout changes to Discord itself remain outside this path.

Each worker receives the current sheet on startup. Rapid edits can replace unread previews. The worker holds the sheet outside the plugin DOM, reparses styles when they change and invalidates the panel and any open menu. Clearing the editor removes the override. The standalone palette validator continues to flag selectors that have no native palette mapping.

### Panel motion and visual effects

The [shared transition code](../native/plugins/compat/panel_motion.inc) animates numeric heights, opacity and artwork brightness in plugin panels. Use `transition` or the property, duration, delay and timing function longhands. Supported timing functions are `linear`, `ease`, `ease-in`, `ease-out` and `ease-in-out`. Quick CSS accepts up to 16 transitions per list and time values up to 10 seconds. The painter also supports underlined text. Opacity applies to a group so overlapping children fade together. The painter limits temporary group storage to 16 MiB and nesting to 16 levels.

While a transition runs, the worker schedules frames at roughly 16 ms intervals. It uses elapsed time and releases the timer when the panel settles or hides. Turning Windows animation effects off applies the end values immediately. This covers a subset of panel CSS. Popup animations, general filters, keyframes and CSS media queries remain unsupported.

Run `node --test tests/panel-motion.test.mjs` to check intermediate frames, reversal and reduced motion. To capture the bundled original player after a desktop test build, use a fresh empty directory in PowerShell.

```powershell
New-Item -ItemType Directory -Path .\build\desktop\frames
.\build\desktop\music-tests.exe --live .\plugins\spotify-controls-js\bundle\spotify-controls-js-bundle.js --capture .\build\desktop\frames
```

The probe renders the component in a separate native test window using a muted Windows media session it owns. It records the cover before, during and after hover and the panel as it expands and collapses. It skips the intermediate frame when Windows animations are off. These captures cannot establish pixel parity with Vencord inside Discord.

### Sliders and input timing

The [shared Slider](../native/plugins/compat/vencord/webpack-common.js) exposes track, fill and handle elements to plugin CSS. The [panel renderer](../native/plugins/compat/panel_layout.inc) compiles selectors when the stylesheet changes. It rechecks node classes, ancestry and hover on each layout. Lengths support simple sums and scalar products or divisions in `calc()`. Nested expressions and general browser layout remain open.

The worker queues a frame on interaction. Continuous drags share a bounded queue and keep the latest position for the captured range. Release works outside its rectangle. Removing the element, replacing it or canceling capture prevents a pending drag from acting on the replacement. BetterDiscord DOM ranges report `input` and `change` events. The Vencord adapter passes numbers to the plugin's slider callbacks. Timers use elapsed time, so extra pointer events cannot fast-forward a plugin's debounce interval.

The native tests change a CSS variable and verify both the hover fill and the visible handle in the rendered image. The menu test exercises volume changes and cancellation. These tests use a local request collector. The independent [BetterDiscord test](../native/plugins/compat/bd_package_tests.cpp) checks step rounding, clamping, queued input, replacement and cancellation.

### Plugin input and playback

[SpotifyControls](../plugins/spotify-controls-js/upstream/PlayerComponent.tsx) builds the buttons, picks the next repeat and shuffle settings, and decides when Previous should restart a track. Its [store](../plugins/spotify-controls-js/upstream/SpotifyStore.ts) makes the requests. The shared adapter translates supported requests to Windows media operations. It validates permissions, the session revision, capabilities and argument ranges. Any valid repeat or shuffle target is accepted for an available, idle control, including its current value. Actual playback depends on the selected player accepting the request.

The [shared panel](../native/plugins/compat/panel_layout.inc) dispatches keydown to the focused element before applying button, range and Tab defaults. Plugins can cancel those defaults with `preventDefault()`. The adapter exposes `document.activeElement`, focus and blur handlers, and the `:focus`, `:focus-visible` and `:focus-within` selectors. The [Windows accessibility provider](../native/plugins/compat/panel_access.hpp) exposes names, roles, values and bounds from the same layout used for mouse input. Queued actions identify a specific node and expire if that node disappears.

[Focus controls](LOCAL_PLUGINS.md#keyboard-controls) requests [Windows foreground activation](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-setforegroundwindow) for the selected worker’s visible panel. Windows can decline the request. Standard text editing, full browser event propagation and full ARIA support remain open.

### Plugin-owned context menus

The [Vencord components](../native/plugins/compat/vencord/menu.jsx) mount the plugin’s own React menu in a separate root. An independent [BetterDiscord ContextMenu](https://docs.betterdiscord.app/api/contextmenu) subset accepts declarative items and groups. Both use the same [native popup window](../native/plugins/compat/popup.hpp), CSS layout and input queue. The worker runs callbacks on its normal tick. No browser or extra process is created per menu.

The native checks retain `song-menu.png` and `album-menu.png` under the build’s session log directory. They read back the popup bitmap and check icons and text separately. The song test supplies a synthetic ID, records the requested clipboard text and links, and checks both URL and URI preferences. The album test checks slider click and drag callbacks. A separate `music-tests.exe --live` run checks an owned silent session’s artwork pixels and Escape dismissal. These checks leave the system clipboard and external apps alone.

The [BetterDiscord fixture](../native/plugins/compat/bd_package_tests.cpp) runs without a Vencord or React host. It verifies grouping, a disabled command, a toggle callback, cancellation on hide and cleanup on stop. Patching Discord’s built-in menus, cross-plugin patch ordering, nested submenus, arbitrary custom controls and exact reference-client styling remain open.

### Rebuild the embedded tools

These commands are for maintainers changing the compiler or shared adapters. Run from the project root. The checked-in bundles keep a normal Windows build offline.

```powershell
$tools = Join-Path $PWD ".local/vencord-compiler"
New-Item -ItemType Directory -Force -Path $tools | Out-Null
Copy-Item scripts/vencord-tools/package*.json $tools
npm ci --prefix $tools --ignore-scripts --no-audit --no-fund
node scripts/vencord-tools/build.mjs $tools
git diff --exit-code -- scripts/vencord-tools
```

## Verification gates

```
node scripts/build-native.mjs --desktop --test --out-dir build/native/verify-dist2
```

Must exit 0 with:

- The package test imports both [event observers](../tests/fixtures/flux/). It checks ordered delivery, nested dispatch, listener mutation, worker isolation, error handling, cleanup, restart and read-only access.
- The desktop controls test starts two worker processes, forces one test worker to exit and checks recovery and persistence after a manager restart.
- `isolated-plugin-surface` verifies two concurrent fake-window runtimes, exact pixels, sequence numbers, stale-output rejection and cleanup.
- `plugin-pixel-readback-warp` checks atlas clipping, BGRA ordering, state restoration and channel retirement. The hardware test is recorded separately when a GPU is available.
- `oneko-original-wrapper` verifies offline resource lookup, actual sprite output, DOM removal and reactivation.
- `source-spotify-controls-js` and `source-spotify-crack-js` start from the original source folders. One checks actual component output and the other checks unsupported patch reporting.
- `verify-vencord-fixtures` compares each bundle's recorded source hashes with the complete adjacent upstream folder. This detects stale inputs. Rebuild and compare the generated files to check the bundle itself.
- `test-spotify-js-live-adapter` checks the original React component, the five rasterized SVGs, title, artist, both times, progress track and hit-tested Pause control. A live stylesheet edit must recolor the native pause icon. It also checks callbacks and layer retirement.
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

For a different source directory, use `--source <directory> --out <file.js>`. The bundler resolves a limited set of Vencord imports from `native/plugins/compat/vencord`. New imports may require shared host support. This separate developer workflow produces the reference fixture bundles for comparison. The desktop importer accepts source directly.

After the native test build above, run the following in an interactive Windows session with media controls available.

```powershell
$bundle = (Resolve-Path plugins/spotify-controls-js/bundle/spotify-controls-js-bundle.js).Path
./build/native/verify-dist2/music-tests.exe --live $bundle
```

The live probe publishes its own silent Windows media session and checks metadata, cover pixels, pause, seek, play and cleanup. It sends Windows mouse messages through native hit testing on an isolated test window. The 120-second fixture must pause, seek to 30 seconds, drag to 90 seconds and resume. The test reads positions from the Windows player. It also reports the median, p95, p99 and maximum for 100 alternating timeline hover and leave events. Timing starts at window message dispatch and stops when Windows accepts the new layer. Measuring physical input and display latency requires a separate trace. These checks do not exercise a Spotify account. The portable app excludes the two development bundles.

### Check event delivery from the portable ZIP

Run the following in an interactive Windows session with media playback available.

```powershell
npm run build:desktop
npm run package:desktop
npm run package:check -- --live-media
```

The ordinary package check imports the original player and both observer fixtures with the extracted manager. It checks the media access headers and the BetterDiscord file contents. The optional live step runs those installed files in separate QuickJS contexts in the native test executable. The original player controls a muted Windows test session. Both observers receive playback and retirement events, and their pause requests must fail. The test uses no Discord account or real Spotify device.

### Placement in Phoenix

For an external client, the shared `accountPanel` slot uses Windows UI Automation to locate a single bottom-left group containing User Settings, microphone and deafen controls. The resolver understands English labels. The panel follows the group's width, sits above its upper edge and hides if the group is missing, ambiguous or stale. The lookup runs on a separate thread while the slot has content.

This is a layered window. It can cover the bottom of the sidebar because Phoenix has not allocated layout space for the plugin. Verify different display scales, locales, expanded covers and resizing before treating placement as equivalent to the original.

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
  element, style, panel layout, lifecycle, global). Skipping them trips
  `assert(list_empty(&rt->gc_obj_list))` in `JS_FreeRuntime`.
- `JS_TAG_OBJECT == -1`; all refcounted tags are negative.
- Debug prints must go to **stderr** — stdout is buffered and lost when the
  process aborts on an assert.
- `document.body.appendChild` must use the real `bpElementAppendChild`. The old
  no-op stub silently dropped React's host node: spotify "passed" but nothing
  ever mounted (`hosts=0`, `dom-paint visible=0`).

## Native layers

Sprites and unstyled text remain passive Windows layers. For documents with stylesheets, the shared renderer handles a subset of CSS variables, selectors, flex rows and columns, spacing, positioning, text and colors. It supports local media cover art, range controls and filled SVG paths using M, L, H, V, C, S and Z commands. Only hit-tested controls receive pointer events. CSS transitions, arbitrary image URLs, full browser layout, keyboard text input and drag gestures outside range inputs remain incomplete. No browser engine ships with the app.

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