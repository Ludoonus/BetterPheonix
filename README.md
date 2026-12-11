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
  </p>

  <p><a href="docs/GETTING_STARTED.md"><strong>Get started</strong></a> · <a href="docs/COMPATIBILITY.md">Current support</a> · <a href="docs/PLAN.md">Roadmap</a> · <a href="CONTRIBUTING.md">Contributing</a></p>
</div>

BetterPheonix is a Windows-first customization project for Discord Phoenix, Discord's native Rust client. It starts with a local theme studio and a source-built native renderer: build a palette, select a background, tune supported appearance settings, and keep the configuration in your own workspace. The studio uses sample content and needs no package installation.

The longer-term goal is a native extension platform inspired by BetterDiscord and Vencord: local custom plugins, managed lifecycle, persistent settings and useful in-client APIs. Oneko, SpotifyControls and SpotifyCrack are the first planned ports. Their [specifications](docs/research/PRIORITY_PLUGINS.md) describe the required native behavior and acceptance checks; the plugin runtime is still in development.

> [!IMPORTANT]
> **Early preview.** Ember colors have been observed in native Phoenix build `2.0.101321`. Wallpaper, opacity and rounding still have known gaps; blur, spacing and text size are preview-only. Read [current support](docs/COMPATIBILITY.md) before using the native renderer.

## Get started

**Studio:** Git and Node.js 22 or newer. No `npm install` step is needed.

```sh
git clone https://github.com/Ludoonus/BetterPheonix.git
cd BetterPheonix
npm start
```

Open **http://127.0.0.1:4317**. Choose Ember, Midnight or Moss, adjust the palette, and save. The studio prepares a theme; native changes require launching an available Phoenix client through BetterPheonix.

**Native Windows setup:** install the C++ toolchain prerequisites, build locally, locate Phoenix and validate the selected executable. Follow the [step-by-step setup guide](docs/GETTING_STARTED.md#use-the-native-windows-renderer).

## Recent Updates

### Unreleased — appearance groundwork and platform roadmap

- **Theme studio:** three presets, local backgrounds, palette controls, versioned documents and native bundle export.
- **Windows renderer:** a standalone source-built launcher with explicit client paths and project-local configuration.
- **Platform direction:** a custom-plugin design, 26 checks for the priority trio, and a pinned catalog of 168 user plugins, six core plugins and 14 API modules.
- **Quality first:** the next milestone repairs native control semantics, image handling and live apply feedback. See the [delivery plan](docs/PLAN.md).

## What works today

| Area | Current state |
| --- | --- |
| Theme authoring | Three presets, eight palette controls, local image selection, import/export and saved settings |
| Native colors | Ember observed on the signed-in Friends screen of the tested Windows build |
| Wallpaper and opacity | Experimental; decoding/reload exercised, with known visual and control-range gaps |
| Corner rounding | Partial native effect on eligible existing corners |
| Blur, spacing, text size | Studio preview only |
| Custom plugin runtime | Planned; existing BetterDiscord/Vencord addons do not run unchanged |

<details>
  <summary><strong>See the theme studio</strong> — sample conversation, no account data</summary>
  <p><img src="assets/screenshots/studio.png" alt="BetterPheonix studio showing the Ember preset, appearance controls and a sample conversation." width="100%"></p>
</details>

## Native extension roadmap

1. **Reliable appearance:** consistent controls, usable photo handling and acknowledged native application.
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

Original BetterPheonix code currently has no open-source licence selected. See [LICENSE](LICENSE) and [third-party notices](THIRD_PARTY_NOTICES.md). The package is marked private to prevent accidental npm publication.

BetterPheonix is independent of Discord, BetterDiscord, Vencord and Sunbird. Their names identify the related platforms and references; no affiliation or endorsement is implied.
