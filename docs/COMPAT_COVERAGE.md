# BetterPhoenix compatibility coverage record

Status: shared adapter slice (2026-12-11). The shared adapter runs original
BetterDiscord/Vencord JavaScript through an embedded QuickJS-NG runtime with
native bindings, discovers ordinary BD/Vencord packages generically, and
validates existing theme CSS against the native styling route. It is not a
claim of full BdApi/Vencord support.

## Runtime and bindings (implemented, gated)

| Contract | Binding | Notes |
| --- | --- | --- |
| `window.requestAnimationFrame` | message-queue timer, 100ms | matches oneko's gate; no busy polling |
| `window.matchMedia` | returns `matches:false` | reduced motion not yet wired to system setting |
| `window.innerWidth/innerHeight` | client window rect | refreshed each tick |
| `document.createElement` | overlay element record | `style`, `isConnected`, `tagName` |
| `element.style.{left,top,backgroundPosition}` | layered-window blit from original GIF sheet | 32px cells, CSS background-position semantics |
| `document.addEventListener("mousemove")` | sampled cursor in client space | frozen when cursor is outside the client |
| `document.body.appendChild` | no-op (element already presented) | |
| `console.{log,warn,error,info,debug}` | per-plugin ordered log | observed in the package gate |
| `setTimeout` / `setInterval` / `clear*` | same 100ms message-queue tick | no extra threads, no busy polling |
| `localStorage` | per-runtime in-memory store | persisted to disk: future work |
| Plugin lifecycle | host start/stop, state.json enabled flag | truthful Running/Stopped status |
| BD/Vencord package discovery | `manifest.json` + `index.js` scanned generically | no Oneko-specific loader |
| `BdApi.DataStore` (get/set/delete) | per-runtime namespaced storage | observed in the package gate |
| `module.exports = { start, stop }` (classic BD plugin contract) | host invokes start after eval and stop before teardown; a throwing start fails the plugin with the original error | observed in the package gate (`bd-lifecycle`) |
| other `BdApi` members (UI, Components, Plugins, Patcher, Alerts, Modal, ContextMenu, webpack, Logger, Notifier) | getter throws actionable TypeError | explicit rejection, never silent no-op |
| `Vencord`, `require` | getter throws actionable TypeError | explicit rejection, never silent no-op |
| TypeScript sources | evaluation fails with the original error | retained Vencord oneko wrapper fixture |

## Theme CSS (implemented: validation + palette extraction, not CSS injection)

`scripts/validate-theme-css.mjs` classifies every at-rule against the native
route and reports unsupported constructs with actionable messages (exit 1 on
gaps). `scripts/extract-theme-palette.mjs` maps the colors a BD/Vencord theme
actually declares (region custom properties) onto the existing native theme
contract (8 named colors + radius/wallpaper/preview) and reports exactly what
was mapped and what kept defaults. The native client is not a web renderer, so
CSS is applied through this contract, never by injecting stylesheet text.
Fixture gate: `theme-palette-extractor` (8/8 slots mapped). The user's
retained themes are reported into the build receipt: quickCss.css is empty;
system24.theme.css is honestly rejected (remote `@import` not fetched).
Applying non-palette CSS constructs to native styling is still future work;
palette extraction alone is NOT full theme compatibility.

## Not supported (explicit gaps, not silently omitted)

- `BdApi` / `Vencord` APIs (React, webpack, Discord internal modules, settings
  storage, toasts, modals, context menus) — access throws an actionable error.
- CSS theme application pipeline (validation only; selector/variable mapping
  to native styling is future work).
- TypeScript sources (install-time compilation not yet wired).
- Multi-element DOM, events beyond `mousemove`, `fetch`/network.
- reduced-motion honoring via the system animation setting.

## Vertical slice

`plugins/oneko-js/` ships the UNMODIFIED pinned original `oneko-original.js`
(MIT, adryd325, revision `c4ee66353b11a44e4a5b7e914a81f8d33111555e`) and the
original `oneko.gif` (SHA-256 pinned in `scripts/build-native.mjs`). The native
C++ transcription under `plugins/oneko/` remains a parity/reference fixture
(80-tick differential gate), not the compatibility claim.

## Gates (all run by `node scripts/build-native.mjs --desktop --test`)

- `oneko-js-live-adapter`: original JS + original GIF through the real
  PluginHost; lifecycle, two-runtime isolation, failed-start cleanup, honest
  CPU/working-set metrics (GetProcessTimes kernel+user; single-instant samples).
- `bd-package-discovery`: generic BD package discovery, shared console/timer/
  storage contracts, actionable BdApi rejection, honest TS rejection.
- `theme-css-validator`: fixture theme classification.