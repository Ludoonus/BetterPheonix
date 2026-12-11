# Oneko provenance

This plugin is a native conversion of the pinned original Oneko engine, not
an independent lookalike.

| Item | Value |
| --- | --- |
| Original engine | https://github.com/adryd325/oneko.js |
| Pinned revision | `c4ee66353b11a44e4a5b7e914a81f8d33111555e` |
| Engine licence | MIT, author adryd325 (`assets/oneko-LICENSE.txt`) |
| Sprite | `assets/oneko.gif`, 256x128, 3,316 bytes |
| Sprite SHA-256 | `f4c5688eb8ee6f22b08ab8df361222307dc6fe2d5bdcfa12582cea694707e66d` |
| Native transcription | `oneko_engine.hpp` (state machine, 1:1) + `oneko.cpp` (Win32 adapter) |
| Parity gate | `oneko_parity_tests.cpp`, run by `npm run build:desktop -- --test` |

Adaptations required by Phoenix (documented in `oneko.cpp`): pointer
coordinates are sampled from the client window instead of DOM `mousemove`
(frozen while the pointer is outside, like missing events); the viewport is
the client rectangle; the sprite sheet is decoded with GDI+ and blitted 1:1
instead of CSS `background-position`; reduced motion is honored via the
system animation setting (a deliberate improvement over the Vencord wrapper's
forced animation). No artwork, settings, timings or state transitions were
invented or removed.

The Vencord wrapper (`oneko__index.ts`) is GPL-3.0-or-later and is not
copied; only its behavior notes informed the wrapper-level contract in
`docs/research/PRIORITY_PLUGINS.md`.

## Remaining gaps (honest status, 2026-12-11)

- **Parity evidence is differential, not live.** `scripts/oneko-differential.mjs`
  executes the retained original `oneko-original.js` in a deterministic stub
  and compares 80 ticks of sprite cell and position against the native engine;
  both gates pass in `npm run build:desktop -- --test`. This proves engine
  parity, not that the DLL renders identically in the live client.
- **Pointer sampling.** The adapter samples the cursor from the client window
  each tick; the original receives DOM `mousemove` anywhere in the document.
  Outside the client the cat freezes (documented deviation).
- **Z-order.** The original sits inside the document; the native overlay is
  TOPMOST across all windows, so it also draws over the BetterPhoenix manager.
- **DPI.** The engine runs in physical pixels of the client rect; at 150%/200%
  scaling the cat moves faster in CSS-pixel terms than on the web (ONE-03 open).
- **Lifecycle.** Repeated enable/disable (ONE-05) and reduced-motion behavior
  are not yet exercised in the packaged app.
- **Adapter architecture.** Per AGENTS.md (2026-12-11) this native
  transcription is a parity/reference fixture only; the product target is the
  shared JS/CSS compatibility adapter running the original sources unchanged.