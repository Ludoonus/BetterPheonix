# BetterPhoenix compatibility coverage record

Status: vertical slice (2026-12-11). The shared adapter runs original
BetterDiscord/Vencord JavaScript through an embedded lightweight JS runtime
(QuickJS, MIT) with native bindings. It is not a claim of full BdApi/Vencord
support.

## Runtime and bindings (implemented)

| Contract | Binding | Notes |
| --- | --- | --- |
| `window.requestAnimationFrame` | message-queue timer, 100ms | matches oneko's gate; no busy polling |
| `window.matchMedia` | returns `matches:false` | reduced motion not yet wired to system setting |
| `window.innerWidth/innerHeight` | client window rect | refreshed each tick |
| `document.createElement` | overlay element record | `style`, `isConnected`, `tagName` |
| `element.style.{left,top,backgroundPosition}` | layered-window blit from original GIF sheet | 32px cells, CSS background-position semantics |
| `document.addEventListener("mousemove")` | sampled cursor in client space | frozen when cursor is outside the client |
| `document.body.appendChild` | no-op (element already presented) | |
| Plugin lifecycle | host start/stop, state.json enabled flag | truthful Running/Stopped status |

## Not supported (explicit gaps, not silently omitted)

- `BdApi` / `Vencord` APIs (React, webpack, Discord internal modules, settings
  storage, toasts, modals, context menus).
- CSS theme import pipeline (palette extraction only; selector/variable mapping
  to native styling is future work).
- TypeScript sources (install-time compilation not yet wired).
- Multi-element DOM, events beyond `mousemove`, `setTimeout`/`setInterval`,
  `console`, `localStorage`, fetch/network.
- reduced-motion honoring via the system animation setting.

## Vertical slice

`plugins/oneko-js/` ships the UNMODIFIED pinned original `oneko-original.js`
(MIT, adryd325, revision `c4ee66353b11a44e4a5b7e914a81f8d33111555e`) and the
original `oneko.gif` (SHA-256 pinned in `scripts/build-native.mjs`). The native
C++ transcription under `plugins/oneko/` remains a parity/reference fixture
(80-tick differential gate), not the compatibility claim.