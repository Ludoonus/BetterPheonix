# BetterPheonix implementation plan

## Product direction

A customization platform for Discord Phoenix, inspired by BetterDiscord and Vencord. Begin with appearance; add broader UI and plugins after the native integration is dependable. Windows desktop is the first target. Mobile adapters are separate future work.

Preserve the project spelling: **BetterPheonix**.

## Architecture

```mermaid
flowchart LR
  Studio[Local theme studio] --> Theme[Versioned theme JSON]
  Theme --> Validator[Shared validator]
  Validator --> Compiler[Native token compiler]
  Compiler --> Files[Project-local CSS and config]
  Files --> Renderer[Windows D3D11 renderer]
  Launcher[Explicit-path standalone launcher] --> Renderer
  Renderer --> Phoenix[Existing native Phoenix process]
```

- **Authoring:** Node standard-library server and browser controls. No frontend dependencies, account tokens, Discord API calls, proxy or message capture. Preview-only controls are labelled and excluded from native output.
- **Theme contract:** Version 1 has palette, wallpaper, opacity, radius and separate preview settings. Validate before saving or exporting; CSS is an adapter output, not the application’s internal theme contract.
- **Initial adapter:** Small MIT C++ renderer built from pinned source, plus our explicit-path launcher. Standard Windows/D3D11 APIs avoid imposing a full GPUI source build before proving the theme experience. A Rust host remains an option for future plugin lifecycle/state handling; it is not required just because the target uses Rust.
- **Ownership:** Project-local runtime/config/assets, one launcher, retained provenance and rollback instructions. No modifications to installed Discord files or account-access gates.
- **Compatibility:** Basic Ember colors are observed on Windows build 2.0.101321. The complete build is not declared supported: wallpaper quality, broader screens, media behavior, performance and reload lifecycle need checks. Record client SHA-256 and renderer build alongside each observation.

## Milestones

### 0 — Groundwork: implemented

- Local project, ignore rules, agent instructions and lightweight checks.
- Saved theme schema and three presets.
- Theme editor with palette, background selection, opacity, corners, import/export and explicit preview-only controls.
- Native bundle export with portable wallpaper path.
- Bounded client inventory with Electron/bootstrap distinction and native executable hashes.
- Vendored source provenance/licences, adapted standalone launcher, successful native build and upstream unit checks.

### 1 — Verify native Windows appearance: initial palette verified

1. **Done for the initial tested account/build:** The native payload opened the normal signed-in Friends screen. No access-gate or login modification was used.
2. **Done for the initial build:** Recorded executable identity for `Discord/phoenix-2.0.101321/Discord.exe`. Repeat this check after client updates.
3. **Done:** Positive explicit-path dry-run, with updater/bootstrap and Electron refusals checked.
4. **Partially done:** An exact-window observation of the native `Zed::Window` shows Ember's plum surfaces and peach accent on Friends. Server/channel/chat views, menus, hover states and corner scale still need systematic checks.
5. **Partially done:** A temporary generated 32×32 RGBA PNG loaded successfully; logs recorded wallpaper mode `wp=1` and changed native quads. The captured frame had a settings overlay, so wallpaper visual quality is not established. Restored original Ember and confirmed `wp=0`, then removed the fixture. Full opacity range, real wallpapers, media preservation, light theme and gradients remain pending.
6. **Partially done:** File saves triggered native CSS reload and wallpaper mode changes without restarting. Ordinary close, Ctrl+R, unthemed launch and frame cost still need checking.

Passing compilation, PE validation and unit tests does not complete this milestone. Keep the initial live palette success separate from the remaining compatibility work.

### 2 — Semantic UI customization: planned

- Inspect the exact GPUI build's element/style pathways before implementing hooks.
- Add scoped spacing, font/text size, panel widths, visibility and blur only where actually supported.
- Add build identity/capability checks, unsupported-build behavior and per-theme opt-outs.
- Preserve interaction, focus, accessibility and media behavior. Avoid a global color replacement that silently changes user content.

### 3 — Plugins and distribution: planned

- Define plugin lifecycle, capability boundaries, configuration and crash recovery.
- Add explicit extension points for settings/UI; choose Rust host and sandbox/runtime based on evidence from milestone 2.
- Package signed or verifiable artifacts with a reversible launch flow, then consider Android/iOS adapters separately.
- Automate releases when a distribution workflow is requested. The source repository is [Ludoonus/BetterPheonix](https://github.com/Ludoonus/BetterPheonix).

## Evidence and open questions

| Finding | Evidence | Limit |
| --- | --- | --- |
| Phoenix replaces Electron with a Rust client | [Discord announcement](https://www.youtube.com/watch?v=y1PDr15raAA) | Does not establish local access |
| Existing Windows theme renderer implements palette, wallpaper, opacity and radii | [Pinned upstream source](https://github.com/sh-ayu/phoenix-themes/tree/19233b0dfca14658b2b4787169493660af5a655b), retained source | Broader compatibility remains unverified |
| Renderer/launcher compile locally and upstream tests pass | `build/native/receipt.json`, retained build log | Build checks alone do not prove rendering |
| Native account access, Ember palette and renderer hook activity | `.local/reports/native-window.json`, private screenshot, `.local/native/phoenix-themes.log` | Friends screen only; no broad compatibility claim |
| Wallpaper loading/reload and restoration | `.local/reports/native-wallpaper-probe.json`, native log | Visual appearance and coverage remain pending |
| Exact installed candidates and hashes | `.local/reports/client-inventory.json` | Bounded static packaging inspection; no account databases |

Open questions: Does the D3D11 renderer behave correctly across all screens, media and wallpaper modes on this Discord fork of GPUI? What per-element identifiers and style entry points survive optimization? What stable plugin boundary can avoid repeated binary-hook maintenance?
