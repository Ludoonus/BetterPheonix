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
| `BdApi`, `Vencord`, `require`, `exports`, `module` | getter throws actionable TypeError | explicit rejection, never silent no-op |
| TypeScript sources | evaluation fails with the original error | retained Vencord oneko wrapper fixture |

## Theme CSS (implemented: validation, not application)

`scripts/validate-theme-css.mjs` classifies every at-rule against the native
route and reports unsupported constructs with actionable messages (exit 1 on
gaps). Fixture theme gate: `tests/fixtures/theme-valid.theme.css` must classify
as fully supported. The user's retained themes (quickCss.css,
system24.theme.css) are reported into the build receipt. Applying validated
selector/variable mappings to native styling is still future work; palette
extraction alone is NOT theme compatibility.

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