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

  <p><a href="docs/GETTING_STARTED.md"><strong>Get started</strong></a> · <a href="docs/COMPATIBILITY.md">Current support</a> · <a href="CONTRIBUTING.md">Contributing</a></p>
</div>

BetterPhoenix aims to run original Vencord and BetterDiscord plugins and themes on native Windows Discord Phoenix, preserving their appearance and behavior. [Compatibility requirements](PLAN.md#what-counts-as-compatible) describe how we verify each addon. Its compact appearance manager uses Windows controls, file dialogs and image decoding. The executable runs independently of Node.js, browsers and a local server.

The Windows source build can [import Vencord source folders](docs/LOCAL_PLUGINS.md#install-a-vencord-plugin), BetterDiscord `.plugin.js` files and [multi-file JavaScript packages](docs/LOCAL_PLUGINS.md#try-a-folder). Drop the plugin folder onto BetterPhoenix or select its entry file or manifest under **Plugins → Add plugin...**. No Node.js setup is needed in the extracted app. Oneko and SpotifyControls have [specific verification results](docs/IMPLEMENTATION_STATUS.md). SpotifyCrack remains unsupported.

> [!IMPORTANT]
> **Early Windows desktop preview.** Ember colors have been observed in native Phoenix build `2.0.101321`. The renderer still uses graphics heuristics, so coverage varies across screens. Read [current support](docs/COMPATIBILITY.md) for tested behavior and remaining gaps.

## Download and run

**[Download BetterPhoenix for Windows x64](https://github.com/Ludoonus/BetterPhoenix/releases/latest/download/BetterPhoenix-windows-x64.zip)** · [All releases and checksums](https://github.com/Ludoonus/BetterPhoenix/releases)

1. Extract the entire ZIP to a folder you can write to.
2. Open **betterphoenix.exe**. The app creates its adjacent **data** folder automatically.
3. For plugins in the current source preview, leave Discord Phoenix open. Go to **Plugins**, look for **Plugins ready**, then enable **Oneko**. [Plugin setup](docs/GETTING_STARTED.md#start-a-plugin) covers multiple open clients.
4. For themes, quit Discord from the tray and choose **Client → Connect Phoenix**. Earlier releases may show **Launch Phoenix**. Check the release notes for the features in your download.

The download runs without Node.js, Git or developer tools. Keep the data folder to preserve themes, backgrounds and settings. Updates are checked automatically and installed through **Restart to update** after verification.

See [setup and first launch](docs/GETTING_STARTED.md), [current support](docs/COMPATIBILITY.md), [live test results](docs/IMPLEMENTATION_STATUS.md), or [build from source](docs/GETTING_STARTED.md#build-from-source).

## Recent Updates

### Current development preview

- **Native manager:** Appearance, Background, Quick CSS, Plugins, Client and Updates pages in a standalone Win32 executable.
- **Backgrounds** support paste, drag, Fit, Fill, zoom and undo. A damaged image leaves your current photo in place.
- **Consistent controls:** zero-to-one opacity ranges shared with the renderer, explicit rounding scope and revision-based native status.
- **Platform direction:** a custom-plugin design, 26 checks for the priority trio, and a pinned catalog of 168 user plugins, six core plugins and 14 API modules.

## What works today

| Area | Current state |
| --- | --- |
| Theme documents | Three presets, eight palette values, asset references, import/export and saved settings |
| Native desktop manager | Portable Windows app; presets, palette dialogs, image picker/drop, save/export and client discovery |
| Native colors | Ember observed on the signed-in Friends screen of the tested Windows build |
| Wallpaper and opacity | Wallpaper observed across the sidebar and chat on Phoenix 2.0.101321 at 96 DPI. [See opacity checks](docs/IMPLEMENTATION_STATUS.md). |
| Corner rounding | Partial native effect on eligible existing corners |
| Apply status | Live session, heartbeat and revision stages; a save alone does not report applied |
| Blur, spacing, text size | Development studio preview only; omitted from the desktop controls |
| Quick CSS in source | Import a palette or [preview CSS on original plugin panels](docs/GETTING_STARTED.md#style-a-plugin-panel). Clear overrides to restore the defaults. |
| Plugins in source | Oneko followed the pointer on Phoenix 2.0.101321. Search, enable and reload [local plugins](docs/LOCAL_PLUGINS.md). Edit [plugin-defined settings](docs/LOCAL_PLUGINS.md#change-plugin-settings). Each enabled JS plugin runs in a separate QuickJS worker. Full BetterDiscord and Vencord compatibility remains open. |

Desktop updates are checked automatically, staged with SHA-256 verification, and applied through a separate helper on restart. See [Update behavior and release setup](docs/UPDATES.md).

## Native extension roadmap

See the [implementation plan](PLAN.md) for native performance targets and release checks. Track planned coverage in the [Vencord worklist](docs/COMPATIBILITY_BACKLOG.csv) and [BetterDiscord worklist](docs/BETTERDISCORD_BACKLOG.csv).

1. **Native desktop app and reliable appearance:** a clean desktop manager, consistent controls, usable photos and acknowledged native application.
2. **Custom-plugin foundation:** local packages, settings, lifecycle, cleanup, capabilities and native UI surfaces.
3. **Oneko:** a pointer-following cat in the real Phoenix window.
4. **SpotifyControls and SpotifyCrack:** real player controls and separately verified Discord policy hooks.
5. **Broader parity:** semantic theming, commands, menus, message utilities, voice, profiles, developer tools and recovery.

The [SDK design](docs/PLUGIN_PLATFORM.md) and [current support](docs/COMPATIBILITY.md) distinguish planned, source-assessed and natively verified work.

## Documentation

| Guide | Use it for |
| --- | --- |
| [Getting started](docs/GETTING_STARTED.md) | Download and set up the app, launch Phoenix and export themes |
| [Updates](docs/UPDATES.md) | Automatic checks, verified staging, restart and release setup |
| [Current support](docs/COMPATIBILITY.md) | Tested scope, preview-only controls and known limitations |
| [Troubleshooting](docs/TROUBLESHOOTING.md) | Build errors, client paths, ports and image problems |
| [Contributing](CONTRIBUTING.md) | Development checks, native verification and source conventions |
| [Plugin platform](docs/PLUGIN_PLATFORM.md) | SDK design, interfaces and first plugin priorities |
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
