# BetterPhoenix compatibility coverage record

The native manager runs a limited set of JavaScript packages in QuickJS-NG. It can load the bundled Oneko script and [local packages](LOCAL_PLUGINS.md). The host uses passive Windows layers for sprites and text panels. The separate D3D11 test channel remains available for probes. Renderer tests check D3D11 output in isolation. The [live verification record](IMPLEMENTATION_STATUS.md) distinguishes that evidence from visible behavior in Phoenix.

The [SpotifyControls fixture](VENCORD_COMPAT.md) renders the original React component and CSS through the shared native layer. [Placement and playback tests](IMPLEMENTATION_STATUS.md) covered one Phoenix build and a silent Windows player. Exact visual parity, an allocated sidebar slot, full pointer interaction and Spotify integration remain unverified. SpotifyCrack is unsupported.

See [VENCORD_COMPAT.md](VENCORD_COMPAT.md) for the QuickJS refcounting rules,
the DOM painter contract, and the verification gates.

## Runtime and bindings (implemented, gated)

| Contract | Binding | Notes |
| --- | --- | --- |
| `window.requestAnimationFrame` | message-queue timer, 100ms | multiple one-shot, cancellable requests |
| `window.matchMedia` | returns `matches:false` | reduced motion not yet wired to system setting |
| `window.innerWidth/innerHeight` | client window rect | refreshed each tick |
| `document.createElement` | host element record | `style`, `isConnected`, `tagName` |
| `element.style.{left,top,backgroundPosition}` | sprite surface from the original GIF sheet | 32px cells, CSS background-position semantics |
| `document.addEventListener("mousemove")` | sampled cursor in client space | frozen when cursor is outside the client |
| `document.body.appendChild` | adds the child to the native tree | |
| `console.{log,warn,error,info,debug}` | per-plugin ordered log | observed in the package gate |
| `setTimeout` / `setInterval` / `clear*` | same 100ms message-queue tick | no extra threads, no busy polling |
| `localStorage` / `window.localStorage` | persistent strings scoped to the plugin ID | restart, Unicode and clearing covered |
| `window.addEventListener` / `removeEventListener` | per-runtime listener list; aborted `signal` removes the entry | `beforeunload` is dispatched once during stop() |
| `AbortController` | constructor on both `window` and the global object (bare `new AbortController()` resolves through global scope) | |
| `requestAnimationFrame` timestamp | advances +100ms per tick | Oneko uses its own 100 ms interval |
| Plugin lifecycle | start, stop, reload and saved activation | one process per enabled script in the desktop app |
| BD/Vencord package discovery | `manifest.json` + `index.js` or a local `.plugin.js` file | no Oneko-specific loader |
| `BdApi.DataStore` (get/set/delete) | persistent string storage | observed in the package gate |
| `BdApi.Data` and bound `new BdApi(name).Data` | save, load and delete JSON values | scoped to the plugin ID |
| `BdApi.UI.showToast` | manager footer notice | one pending message per worker |
| `module.exports` object or class | host invokes start after eval and stop before teardown; a throwing start fails the plugin with the original error | observed in the package gate (`bd-lifecycle`) |
| other `BdApi` members (Components, Plugins, Patcher, Alerts, Modal, ContextMenu, webpack, Logger, Notifier) | getter throws actionable TypeError | explicit rejection, never silent no-op |
| `Vencord`, `require` | getter throws actionable TypeError | explicit rejection, never silent no-op |
| TypeScript sources | evaluation fails with the original error | retained Vencord oneko wrapper fixture |

## Native Quick CSS

The native editor reads local UTF-8 CSS and applies a subset of opaque root-level colors to a copy of the base palette. Tests exercise variable aliases, lookups, fallback, removal, invalid edits and persistence. After a desktop test build, run `node scripts/validate-theme-css.mjs theme.css` for strict diagnostics or `node scripts/extract-theme-palette.mjs theme.css` to write a new JSON palette. Both tools run the same native compiler. The exporter preserves defaults for missing slots and refuses to overwrite an existing file. Their output alone cannot certify a theme in Phoenix. The build uses repository fixtures only.

## Not supported (explicit gaps, not silently omitted)

- `BdApi` / `Vencord` APIs (React, webpack, Discord internal modules, modals and context menus).
- Arbitrary browser selectors, layout, stylesheet URL imports and file watching.
- TypeScript sources (install-time compilation not yet wired).
- Multi-element DOM, events beyond `mousemove`, `fetch`/network.
- reduced-motion honoring via the system animation setting.

## Vertical slice

`plugins/oneko-js/` ships the UNMODIFIED upstream original `oneko-original.js`
(MIT, adryd325/oneko.js `main` as of 2026-12-11 — the same file Vencord's oneko
plugin bundles; it adds the `beforeunload` + `AbortController` teardown path)
and the original `oneko.gif` (SHA-256 pinned in `scripts/build-native.mjs`). The
native C++ transcription under `plugins/oneko/` remains a parity/reference
fixture (80-tick differential gate), not the compatibility claim.

The December 12 [extracted app test](IMPLEMENTATION_STATUS.md) verified the sprite layer with Phoenix 2.0.101321. It followed the pointer, passed input to Phoenix and disappeared on disable. This result covers the Oneko JS package only.

## Gates (all run by `node scripts/build-native.mjs --desktop --test`)

- `oneko-js-live-adapter`: original JS + original GIF through the real
  PluginHost; lifecycle, two-runtime isolation, failed-start cleanup, honest
  CPU/working-set metrics (GetProcessTimes kernel+user; single-instant samples).
- `bd-package-discovery`: generic BD package discovery, shared console/timer/
  storage contracts, actionable BdApi rejection, honest TS rejection.
- `theme-css-validator`: fixture theme classification.