# Current native gaps and plugin boundary

As of **December 10, 2026 (America/New_York)**. This is a planning audit, with no new Discord launch, injection, input, DLL build, or user-photo inspection. Source observations and proposals are distinguished below. Exact local hashes and remote source pins are retained in .local/research/native-gaps/source-receipt.json.

## Source-observed control truth table

The authoring document and native renderer currently have different semantics. A saved document is not evidence that every control affected Discord.

| Control | Current native behavior | Consequence / required M0 decision |
|---|---|---|
| Eight palette colors | Exported to eight supported variables. Native transforms matching GPU colors and guesses rail/sidebar/chat roles from geometry. | Some elements are missed or share a transform. Verify coverage across Friends, channel, settings, menus, media, light/dark modes and zoom; avoid claiming selector-level control. |
| Background image | Local file decoded by Windows WIC; centered cover-fit native shader. | Browser preview support does not prove native decode or visual quality. Surface decode/upload/draw errors. |
| Wallpaper opacity | JS accepts 0–1; CSS and JSON native parsers accept only 0.05–1. | Values below 0.05 are ignored; default is 0.35. Implement explicit zero/disabled semantics and one shared supported range. |
| Panel opacity | JS accepts 0–1; native parsers accept only 0.25–1. GPU logic additionally scales chat ×0.25, sidebars/header ×0.42, and a primary root ×0.38. | A displayed 78% is not an actual 78% panel alpha. Replace hidden role multipliers with documented semantics shared by preview, export and native. |
| Corner radius | Multiplies existing quad radii only when >0.5 and <24. | Cannot round a square starting at zero; radii of 24 or more are excluded. Label the current scope and move toward identified elements for predictable controls. |
| Blur / density / preview text size | Deliberately excluded from native CSS. | Preview-only. Native font scale exists separately in backend config but is not this preview font-size control. |

Evidence: [document validation/export](../../src/theme.mjs#L36), [native variable ranges](../../vendor/phoenix-themes/src/theme_css.hpp#L390), [config defaults/ranges](../../vendor/phoenix-themes/src/config.hpp#L13), [role guesses and alpha transforms](../../vendor/phoenix-themes/src/d3d_theme_hook.hpp#L439), [radius exclusion](../../vendor/phoenix-themes/src/d3d_theme_hook.hpp#L595). JS radius range is 0–2 versus backend 0–2.5; the narrower UI range itself is not a broken control.

## Source-observed wallpaper gaps beyond upload handling

- WIC uses frame 0 and rejects dimensions above 8192 on either axis. Animated images become static. No EXIF orientation transform is performed in this loader. Browser decoders and available WIC codecs can differ. [Decoder](../../vendor/phoenix-themes/src/wallpaper_d3d.hpp#L244).
- The shader samples RGB, ignores the image's alpha channel, and blends against a theme base color. Transparent PNG behavior can therefore differ from the browser. Fit is always centered cover; there is no native crop/focal-point/contain setting. [Shader](../../vendor/phoenix-themes/src/wallpaper_d3d.hpp#L138).
- A failed decode clears the previous wallpaper. Path/stamp are cached before success, so retrying an unchanged failed asset can skip decoding. There is only a generic failure log, without dimensions, codec or HRESULT. [Apply path](../../vendor/phoenix-themes/src/phoenix_themes.cpp#L834).
- The 350 ms watcher checks CSS/config/override stamps. Image stamps are checked only inside apply, so an image-file edit alone does not trigger reload. This corrects the earlier broader description of image watching. [Watcher](../../vendor/phoenix-themes/src/phoenix_themes.cpp#L871).
- Wallpaper composition depends on recognized D3D11 backbuffers, clear operations, dirty rectangles and structural panel heuristics. A “Loaded wallpaper image” log proves CPU decode, not correct compositing, crop, color or media preservation. [Render hooks](../../vendor/phoenix-themes/src/d3d_theme_hook.hpp#L845).

Previously recorded evidence remains narrow: Ember appeared in the native Friends screen on stable 2.0.101321; decode/reload were exercised. It does not settle wallpaper quality or broad screen coverage.

## Proposed M0 native acknowledgement and acceptance

Give each saved theme a revision and canonical document/asset hashes. Native should atomically publish a separate status record containing session ID, PID plus creation time, executable hash, requested/parsed/first-presented revisions, effective supported values, warnings, heartbeat, image dimensions/codec, and per-stage errors. Keep desired config and observed status separate to avoid watcher feedback loops. A first-presented acknowledgement belongs after successful native rendering of that revision; CPU decode alone is an earlier phase. Expire stale sessions. Never infer live acknowledgement from the saved runtime screenshot or old log.

The UI should distinguish **saved**, **waiting for native**, **native loaded**, **native presented**, and **failed/unsupported**. Keep the last valid wallpaper on a failed replacement and offer a real retry. No account tokens belong in status or plugin APIs.

M0 acceptance: exact zero opacity works; each exposed value either has documented native effect or is explicitly preview-only; synthetic opaque/transparent, portrait/landscape, EXIF-rotated, corrupt, unsupported and oversized fixtures produce deterministic outcomes; failed replacements preserve the previous valid image; same-file retry and external image replacement work; screenshots verify crop and opacity across resize/DPI/zoom, menus, media and settings. The desktop client stays usable after renderer errors.

## Proposed plugin boundary and first three ports

The current DLL is a visual renderer, not a plugin host, DOM, React tree or Discord state dispatcher. BD/Vencord JavaScript cannot run unchanged simply because a JS engine is added.

| Priority plugin | Native capability required | Acceptance gate |
|---|---|---|
| Oneko | Local sprite atlas, animation lifecycle, passive client-local pointer coordinates, and a final overlay paint pass in the actual Phoenix window. The existing wallpaper/background pass is not that overlay. | Cat follows inside native Discord, survives DPI/resize, never captures clicks or draws over unrelated windows, pauses appropriately, and removes timers/textures on disable. A cat only in the web studio does not qualify. |
| SpotifyControls | A semantic panel slot above the native account row, owned UI nodes/buttons/progress, live media state and a broker for playback commands. | Real track/art/progress update; available commands act on the intended Spotify session; missing session/device or unsupported operation is visible; plugin unload removes panel and subscriptions. |
| SpotifyCrack behavior | Separate local hooks for voice auto-pause and idle activity, plus a separately mapped profile/listen-along eligibility path. These are distinct from playback UI. | Voice/idle behavior tested separately, each capability reported per executable hash, disable restores original behavior, unsupported locators remain off. Listen-along is not marked complete just because voice/idle tweaks work. |

Source comparison: Vencord's [Oneko](https://github.com/Vendicated/Vencord/blob/d2ca11f59747f1c4fb7c10a3fee62c2ef40186f2/src/plugins/oneko/index.ts) fetches a DOM script; its [SpotifyControls store](https://github.com/Vendicated/Vencord/blob/d2ca11f59747f1c4fb7c10a3fee62c2ef40186f2/src/plugins/spotifyControls/SpotifyStore.ts) uses webpack/Flux state and authenticated Spotify commands; [SpotifyCrack](https://github.com/Vendicated/Vencord/blob/d2ca11f59747f1c4fb7c10a3fee62c2ef40186f2/src/plugins/spotifyCrack/index.ts) changes client profile eligibility and voice/idle behavior. These implementation hooks do not exist in our renderer.

For Oneko, the directly referenced [upstream script](https://github.com/adryd325/oneko.js/tree/c4ee66353b11a44e4a5b7e914a81f8d33111555e) has an [MIT licence](https://github.com/adryd325/oneko.js/blob/c4ee66353b11a44e4a5b7e914a81f8d33111555e/LICENSE). A native port can use that source with its notices rather than copy the GPL wrapper or fetch/evaluate remote JavaScript at runtime.

For a first Windows media broker, [system media sessions](https://learn.microsoft.com/en-us/uwp/api/windows.media.control.globalsystemmediatransportcontrolssessionmanager) are an option for available playback/metadata commands without exposing account secrets to plugins. Full Spotify Connect behavior would need an authenticated broker and additional capabilities. Spotify's [playback API](https://developer.spotify.com/personal/documentation/web-api/reference/start-a-users-playback) requires Premium and playback scope; local eligibility changes do not grant service entitlements.

## Source-observed alternatives; proposed host choice

**Sunbird:** pinned source `944db063361488555c27196998a39c778d6ec54d` has an explicit native user-panel hook and [UI resource API](https://github.com/sunbird-tools/sunbird/blob/944db063361488555c27196998a39c778d6ec54d/wit/ui.wit#L312), [lifecycle/grant worlds](https://github.com/sunbird-tools/sunbird/blob/944db063361488555c27196998a39c778d6ec54d/wit/worlds.wit), and both WIT/Rust SDK and QuickJS binding code. Its [user-panel implementation](https://github.com/sunbird-tools/sunbird/blob/944db063361488555c27196998a39c778d6ec54d/crates/runtime-desktop/src/user_panel.rs#L158) turns panels off when required locators are unavailable. Its [Spotify module](https://github.com/sunbird-tools/sunbird/blob/944db063361488555c27196998a39c778d6ec54d/crates/runtime-desktop/src/spotify.rs) independently gates and restores voice/idle patches. This is concrete evidence of feasible semantic boundaries, not verification on our Windows build or full listen-along support. Current source differs from the older TypeScript-only README description; pin an actual interface before integration.

**re-style / element rules:** the author's [prototype repository](https://github.com/refact0r/sunbird-element-themes/blob/163c4061762ae961899e1d02fbf44337469d2d90/README.md) says element rules require an unreleased Sunbird change, are Apple-silicon macOS-only, and were checked only on build 2498. Frosted/background variants require additional local changes. They are design evidence, not a ready Windows dependency. No root licence for these theme prototypes was present in the inspected tree.

**Independent BetterPheonix host:** keeps our loader, plugin API and lifecycle under our control and avoids making another installed mod a prerequisite. It still needs a semantic bridge: build-specific layout/paint and state/dispatch locators, capability discovery, cleanup, and safe update fallback. [GPUI's Element lifecycle](https://github.com/zed-industries/gpui/blob/96d5a490dcbda44d216a09ef2865414f26aa94d2/crates/gpui/src/element.rs#L53) separates layout, prepaint and paint; GPU recoloring alone cannot supply those semantic operations in a precompiled Discord fork. Proposal: define small versioned host APIs for overlay, UI slots, media and selected state hooks; put custom plugin lifecycle/storage/settings behind them; add adapters rather than promise webpack/React compatibility.

Licence facts: current Sunbird workspace declares **EUPL-1.2**, with source/distribution and compatibility terms in its [licence](https://github.com/sunbird-tools/sunbird/blob/944db063361488555c27196998a39c778d6ec54d/LICENSE). Vencord files declare **GPL-3.0-or-later**; copying their implementations requires retaining applicable notices/terms. Upstream [GPUI crate metadata](https://github.com/zed-industries/gpui/blob/96d5a490dcbda44d216a09ef2865414f26aa94d2/crates/gpui/Cargo.toml#L8) declares **Apache-2.0**, while our existing renderer is MIT with MinHook notices. Do not assume an adapter, DLL or IPC boundary automatically decides derivative-work licence obligations. Independently implementing the documented behavior and importing third-party code are separate project choices.
