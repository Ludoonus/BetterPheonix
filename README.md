<div align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="assets/brand/banner-dark.svg">
    <source media="(prefers-color-scheme: light)" srcset="assets/brand/banner-light.svg">
    <img src="assets/brand/banner-dark.svg" alt="BetterPhoenix — Make Phoenix yours." width="100%">
  </picture>

  <p><strong>Native customization for Discord Phoenix.</strong></p>

  <p>
    <a href="https://github.com/Ludoonus/BetterPhoenix/actions/workflows/checks.yml"><img src="https://github.com/Ludoonus/BetterPhoenix/actions/workflows/checks.yml/badge.svg?branch=main" alt="Checks"></a>
    <a href="docs/COMPATIBILITY.md"><img src="https://img.shields.io/badge/status-early_preview-f4b18b?style=flat-square&amp;labelColor=211a27" alt="Status: early preview"></a>
    <a href="docs/GETTING_STARTED.md"><img src="https://img.shields.io/badge/native-Windows_x64-c2adf4?style=flat-square&amp;labelColor=211a27" alt="Native target: Windows x64"></a>
    <a href="https://github.com/Ludoonus/BetterPhoenix/releases/latest"><img src="https://img.shields.io/github/v/release/Ludoonus/BetterPhoenix?style=flat-square&amp;labelColor=211a27" alt="Latest release"></a>
    <a href="LICENSE"><img src="https://img.shields.io/badge/license-Apache_2.0-c2adf4?style=flat-square&amp;labelColor=211a27" alt="Licence: Apache 2.0"></a>
  </p>

  <p><a href="docs/GETTING_STARTED.md"><strong>Get started</strong></a> · <a href="docs/COMPATIBILITY.md">Current support</a> · <a href="docs/PLAN.md">Roadmap</a> · <a href="CONTRIBUTING.md">Contributing</a></p>
</div>

BetterPhoenix is a native Windows desktop companion for customizing Discord Phoenix. Its compact appearance manager uses Windows controls, file dialogs and image decoding. The executable runs independently of Node.js, browsers and a local server.

The extension platform is inspired by BetterDiscord and Vencord: local custom plugins, managed lifecycle, persistent settings and useful in-client APIs. Oneko, SpotifyControls and SpotifyCrack are the first planned ports. Their [specifications](docs/research/PRIORITY_PLUGINS.md) describe the required behavior and acceptance checks. The plugin runtime is not available yet; the desktop Plugins page records those priorities.

> [!IMPORTANT]
> **Early Windows desktop preview.** Ember colors have been observed in native Phoenix build `2.0.101321`. The renderer still uses graphics heuristics, so coverage varies across screens. Read [current support](docs/COMPATIBILITY.md) for tested behavior and remaining gaps.

## Download and run

**[Download BetterPhoenix for Windows x64](https://github.com/Ludoonus/BetterPhoenix/releases/latest/download/BetterPhoenix-windows-x64.zip)** · [All releases and checksums](https://github.com/Ludoonus/BetterPhoenix/releases)

1. Extract the entire ZIP to a folder you can write to.
2. Open **betterphoenix.exe**. The app creates its adjacent **data** folder automatically.
3. Choose your appearance, then use **Client** to find, validate and launch your installed native Phoenix client.

The download runs without Node.js, Git or developer tools. Keep the data folder to preserve themes, backgrounds and settings. Updates are checked automatically and installed through **Restart to update** after verification.

See [setup and first launch](docs/GETTING_STARTED.md), [current support](docs/COMPATIBILITY.md), or [build from source](docs/GETTING_STARTED.md#build-from-source).

## Recent Updates

### 0.1.0 — native desktop preview

- **Native manager:** Appearance, Background, Plugins, Client and Updates pages in a standalone Win32 executable.
- **Better backgrounds:** full image decoding, EXIF orientation, bounded resizing, thumbnails and portable PNG assets; invalid replacements preserve the selected image.
- **Consistent controls:** zero-to-one opacity ranges shared with the renderer, explicit rounding scope and revision-based native status.
- **Platform direction:** a custom-plugin design, 26 checks for the priority trio, and a pinned catalog of 168 user plugins, six core plugins and 14 API modules.

## What works today

| Area | Current state |
| --- | --- |
| Theme documents | Three presets, eight palette values, asset references, import/export and saved settings |
| Native desktop manager | Portable Windows app; presets, palette dialogs, image picker/drop, save/export and client discovery |
| Native colors | Ember observed on the signed-in Friends screen of the tested Windows build |
| Wallpaper and opacity | Decoded image import and matching 0–1 controls; broad native visual coverage remains experimental |
| Corner rounding | Partial native effect on eligible existing corners |
| Apply status | Live session, heartbeat and revision stages; a save alone does not report applied |
| Blur, spacing, text size | Development studio preview only; omitted from the desktop controls |
| Custom plugin runtime | Planned; existing BetterDiscord/Vencord addons do not run unchanged |

Desktop updates are checked automatically, staged with SHA-256 verification, and applied through a separate helper on restart. See [Update behavior and release setup](docs/UPDATES.md).

## Native extension roadmap

1. **Native desktop app and reliable appearance:** a clean desktop manager, consistent controls, usable photos and acknowledged native application.
2. **Custom-plugin foundation:** local packages, settings, lifecycle, cleanup, capabilities and native UI surfaces.
3. **Oneko:** a pointer-following cat in the real Phoenix window.
4. **SpotifyControls and SpotifyCrack:** real player controls and separately verified Discord policy hooks.
5. **Broader parity:** semantic theming, commands, menus, message utilities, voice, profiles, developer tools and recovery.

The [product goal](docs/GOAL.md), [delivery plan](docs/PLAN.md), [SDK design](docs/PLUGIN_PLATFORM.md) and [reference backlog](docs/feature-backlog.json) distinguish planned, source-assessed and natively verified work.

## Documentation

| Guide | Use it for |
| --- | --- |
| [Getting started](docs/GETTING_STARTED.md) | Download and set up the app, launch Phoenix and export themes |
| [Updates](docs/UPDATES.md) | Automatic checks, verified staging, restart and release setup |
| [Current support](docs/COMPATIBILITY.md) | Tested scope, preview-only controls and known limitations |
| [Troubleshooting](docs/TROUBLESHOOTING.md) | Build errors, client paths, ports and image problems |
| [Contributing](CONTRIBUTING.md) | Development checks, native verification and source conventions |
| [Roadmap](docs/PLAN.md) | Milestones, dependencies and acceptance gates |
| [Brand](docs/BRAND.md) | Name, original artwork and visual conventions |

## Development

```sh
npm run check
npm run docs:check
npm test
```

Windows native build and checks:

```sh
npm run build:desktop
```

GitHub Actions checks JavaScript on Windows/Linux with Node 22/26, documentation links and the inventory, plus the Windows desktop and renderer build. `npm run studio` opens the optional browser development prototype; `npm run smoke` checks that prototype with an existing Chrome installation. See [Contributing](CONTRIBUTING.md) for details.

## Credits and licensing

The native appearance adapter is based on [Phoenix Themes](https://github.com/sh-ayu/phoenix-themes), pinned with its MIT notice and bundled MinHook licence. [BetterDiscord](https://github.com/BetterDiscord/BetterDiscord) and [Vencord](https://github.com/Vendicated/Vencord) are feature and documentation references; their plugins require native ports or explicit compatibility work.

Original BetterPhoenix code, documentation and branding are licensed under [Apache 2.0](LICENSE). See [NOTICE](NOTICE) and the [third-party notices](THIRD_PARTY_NOTICES.md) for retained attribution and dependency licences. The package is marked private to prevent accidental npm publication.

BetterPhoenix is independent of Discord, BetterDiscord, Vencord and Sunbird. Their names identify the related platforms and references; no affiliation or endorsement is implied.
