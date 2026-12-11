# BetterPhoenix product goal

As of **2026-12-10, America/New_York**. Execution status and dependencies live in [PLAN.md](PLAN.md).

## Objective

Build a clean, lightweight **native Windows desktop application** and custom-plugin platform for Discord Phoenix, with the useful feature coverage of BetterDiscord and Vencord, starting with trustworthy appearance controls and **Oneko, SpotifyCrack and SpotifyControls**. The manager must work without a browser, web-app window or localhost HTTP server. The existing browser studio is a development prototype, not the product UI.

The reference is the user's actual Discord experience: controls must change the native client, plugins must execute through a native integration, and failures must be visible and recoverable. A browser preview, a written config file, or a loaded DLL alone does not satisfy that goal.

## What completion means

1. **The manager is a native desktop app.** It launches into a compact appearance/plugin/client interface without a browser or local web server. File picking, image preview, keyboard navigation, status and settings are native. Measure startup, idle memory and package size before choosing the toolkit; avoid an Electron or embedded-webview wrapper as a substitute.
2. **Appearance works end to end.** Supported palette, wallpaper, transparency, rounding, typography and layout settings have native implementations, a documented range, an apply receipt from the running client, and repeatable visual checks. Controls unsupported by a particular build are clearly unavailable.
3. **Images are easy to use.** Choose, drop or paste an image; inspect a thumbnail and dimensions; adjust the supported framing options; apply; undo or remove it. Invalid files, orientation, decoding errors and unsupported formats produce useful feedback without losing the previous background.
4. **Custom plugins are real.** A user can install an original local plugin, inspect its required capabilities, enable it, change its settings, reload it and remove it. Restart preserves enabled state; disabling removes its handlers, timers and surfaces; a failing plugin does not make the client unusable.
5. **The requested trio works in native Phoenix.** Oneko follows the pointer within the intended window and cleans up correctly. SpotifyControls reports the real active Spotify session and provides each advertised working action. SpotifyCrack has separately verified behavior for its three upstream features; unsupported hooks are reported instead of faking success.
6. **Parity is tracked rather than assumed.** Every item in the pinned Vencord inventory and each BetterDiscord platform capability has an explicit outcome: native implementation, verified port, supported subset with named gaps, justified platform/service limitation, or unfinished work. Unassessed items remain unfinished. New community plugins enter a continuing compatibility backlog.
7. **Updates are manageable.** Client and bridge identities are checked, incompatible hooks are disabled, a last-known-good configuration is recoverable, and the regular Discord launch path remains usable.
8. **The result is maintainable.** A versioned SDK, plugin examples, source attribution, a compatibility matrix and meaningful native regression checks accompany the implementation.

## Priority agreement

- **P0:** build the lightweight native desktop manager while repairing the appearance contract, photo workflow and apply feedback exposed by the prototype.
- **P1:** establish the plugin host and SDK, then deliver Oneko, SpotifyControls and SpotifyCrack. All three are requested priorities. Controls may reach an initial OS-backed implementation before the deeper Discord hooks needed by SpotifyCrack are available.
- **P2:** expand semantic styling, plugin management and shared APIs, then work through the complete feature backlog.
- **P3:** broader compatibility, packaging and additional operating systems after Windows behavior is dependable.

## Definition of parity

Phoenix has a native GPUI interface. Existing Vencord source patches and BetterDiscord DOM/React/webpack integrations require ports or mapped APIs. The target is useful behavior and a capable extension platform. Existing `.plugin.js`, Vencord source files and arbitrary `.theme.css` selectors are not declared compatible merely because they can be imported.

Third-party plugin catalogs keep changing, and custom code is unbounded. Full coverage is therefore a versioned, measured program of work, with a maintained inventory and porting process. It is not a promise that every future addon will run unchanged.

CSS theme portability is an explicit user requirement: provide existing BetterDiscord/Vencord .theme.css/.css imports, theme URLs and Quick CSS with live reload. Build native styling and selector/variable compatibility so existing theme source can be reused with minimal changes, including layout and typography. Verify real themes in Phoenix and expose precise adaptation diagnostics; extracting a palette alone does not satisfy this requirement.

## Current evidence

- Initial Ember palette: observed on native Windows Phoenix `2.0.101321`.
- Wallpaper: image load/mode change observed; visual coverage remains incomplete.
- Native application feedback: no revision acknowledgement protocol yet.
- Current photo validation: a non-decodable 24-byte PNG-shaped payload was accepted and saved in an isolated reproduction.
- Custom plugin host and the requested trio: **not implemented**.

See [the current editor audit](research/CURRENT_EDITOR_GAPS.md), [native audit](research/CURRENT_NATIVE_GAPS.md), [priority plugin specifications](research/PRIORITY_PLUGINS.md), and [reference catalog](research/PARITY_CATALOG.md). Those findings define the next implementation work.

## Desktop updates

Automatic desktop release checks, verified background staging and safe restart installation are required. Use the official BetterPhoenix release manifest, fixed distribution files, same-volume staging, rollback and preserved user settings. Custom-plugin updates extend the addon registry after its lifecycle exists. [UPDATES.md](UPDATES.md) records the current implementation and release contract.
