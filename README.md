<div align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="assets/brand/banner-dark.svg">
    <source media="(prefers-color-scheme: light)" srcset="assets/brand/banner-light.svg">
    <img src="assets/brand/banner-dark.svg" alt="BetterPheonix — Make Phoenix yours." width="100%">
  </picture>

  <p><strong>Native customization for Discord Phoenix.</strong></p>

  <p>
    <a href="https://github.com/Ludoonus/BetterPheonix/actions/workflows/checks.yml"><img src="https://github.com/Ludoonus/BetterPheonix/actions/workflows/checks.yml/badge.svg?branch=main" alt="Checks"></a>
    <a href="docs/COMPATIBILITY.md"><img src="https://img.shields.io/badge/status-early_preview-f4b18b?style=flat-square&amp;labelColor=211a27" alt="Status: early preview"></a>
    <a href="docs/GETTING_STARTED.md"><img src="https://img.shields.io/badge/native-Windows_x64-c2adf4?style=flat-square&amp;labelColor=211a27" alt="Native target: Windows x64"></a>
    <a href="https://nodejs.org/"><img src="https://img.shields.io/badge/Node.js-22%2B-a8c8aa?style=flat-square&amp;labelColor=211a27" alt="Node.js 22 or newer"></a>
    <a href="LICENSE"><img src="https://img.shields.io/badge/license-Apache_2.0-c2adf4?style=flat-square&amp;labelColor=211a27" alt="Licence: Apache 2.0"></a>
  </p>

  <p><a href="docs/GETTING_STARTED.md"><strong>Get started</strong></a> · <a href="docs/COMPATIBILITY.md">Current support</a> · <a href="docs/PLAN.md">Roadmap</a> · <a href="CONTRIBUTING.md">Contributing</a></p>
</div>

BetterPheonix is a Windows-first customization project for Discord Phoenix, Discord's native Rust client. The product direction is a clean, lightweight native desktop companion for appearance, backgrounds and custom plugins. The current source provides the native appearance renderer, standalone launcher, theme documents and development tooling. A native desktop manager is the next interface milestone.

The extension platform is inspired by BetterDiscord and Vencord: local custom plugins, managed lifecycle, persistent settings and useful in-client APIs. Oneko, SpotifyControls and SpotifyCrack are the first planned ports. Their [specifications](docs/research/PRIORITY_PLUGINS.md) describe the required native behavior and acceptance checks; the plugin runtime is still in development. The existing browser studio remains a development prototype, rather than the planned desktop application's interface.

> [!IMPORTANT]
> **Early preview.** Ember colors have been observed in native Phoenix build `2.0.101321`. Wallpaper, opacity and rounding still have known gaps; blur, spacing and text size are preview-only. Read [current support](docs/COMPATIBILITY.md) before using the native renderer.

## Get started

**Current source build:** Windows x64, Git, Node.js 22+, C++ tools and a Windows SDK. See the [prerequisites and launch guide](docs/GETTING_STARTED.md#requirements). No `npm install` step is needed.

```sh
git clone https://github.com/Ludoonus/BetterPheonix.git
cd BetterPheonix
npm run build:native
npm run inspect
```

Select an available native Phoenix executable from the inventory, validate it, and launch it through BetterPheonix. Follow the [step-by-step Windows guide](docs/GETTING_STARTED.md#use-the-native-windows-renderer). The current launch flow is command-line based; the native desktop manager has not shipped yet.

## Recent Updates

### Unreleased — appearance groundwork and platform roadmap

- **Appearance groundwork:** three presets, versioned theme documents and native bundle export; a native desktop manager is the next interface milestone.
- **Windows renderer:** a standalone source-built launcher with explicit client paths and project-local configuration.
- **Platform direction:** a custom-plugin design, 26 checks for the priority trio, and a pinned catalog of 168 user plugins, six core plugins and 14 API modules.
- **Quality first:** the next milestone repairs native control semantics, image handling and live apply feedback. See the [delivery plan](docs/PLAN.md).

## What works today

| Area | Current state |
| --- | --- |
| Theme documents | Three presets, eight palette values, asset references, import/export and saved settings |
| Native desktop manager | Planned; the current source uses a command-line launch flow |
| Native colors | Ember observed on the signed-in Friends screen of the tested Windows build |
| Wallpaper and opacity | Experimental; decoding/reload exercised, with known visual and control-range gaps |
| Corner rounding | Partial native effect on eligible existing corners |
| Blur, spacing, text size | Studio preview only |
| Custom plugin runtime | Planned; existing BetterDiscord/Vencord addons do not run unchanged |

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
| [Getting started](docs/GETTING_STARTED.md) | Requirements, studio setup, native build, launch and export |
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
npm run build:native
```

GitHub Actions checks JavaScript on Windows/Linux with Node 22/26, documentation links and the inventory, plus the Windows native build. The optional `npm run smoke` uses an existing Chrome installation for the studio's browser flow. See [Contributing](CONTRIBUTING.md) for details.

## Credits and licensing

The native appearance adapter is based on [Phoenix Themes](https://github.com/sh-ayu/phoenix-themes), pinned with its MIT notice and bundled MinHook licence. [BetterDiscord](https://github.com/BetterDiscord/BetterDiscord) and [Vencord](https://github.com/Vendicated/Vencord) are feature and documentation references; their plugins require native ports or explicit compatibility work.

Original BetterPheonix code, documentation and branding are licensed under [Apache 2.0](LICENSE). See [NOTICE](NOTICE) and the [third-party notices](THIRD_PARTY_NOTICES.md) for retained attribution and dependency licences. The package is marked private to prevent accidental npm publication.

BetterPheonix is independent of Discord, BetterDiscord, Vencord and Sunbird. Their names identify the related platforms and references; no affiliation or endorsement is implied.
