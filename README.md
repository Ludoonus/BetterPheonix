# BetterPheonix

BetterDiscord / Vencord but for the Rust rewrite of Discord: Phoenix. **Windows desktop first.**

BetterPheonix starts with UI and background customization: a local theme studio, versioned theme documents, portable native exports, a client inventory command, and a source-built standalone Windows renderer. The studio works without npm dependencies and uses sample conversation content, so themes can be designed independently of a running Discord session.

**Ember colors were verified in the signed-in native Friends screen on build 2.0.101321.** Native wallpaper loading and live theme reload were exercised; wallpaper visual quality and broader UI behavior still need checking. Plugins and semantic layout customization are planned after the appearance adapter is dependable.

## Try the studio

From this directory, with Node.js 22 or newer:

```powershell
node scripts/cli.mjs studio
```

Open **http://127.0.0.1:4317**. No dependency installation is required. Choose Ember, Midnight or Moss, edit the palette, pick a local background, adjust opacity and corners, then save. The conversation is sample content. Changes are local until Phoenix is launched through the native launcher.

## Recent Updates

### Unreleased — initial appearance groundwork

- Added the local editor, three presets, theme validation and native bundle export.
- Added a standalone Windows launcher and pinned renderer source with retained licences.
- Verified Ember colors on Phoenix `2.0.101321`; broader rendering checks remain in the [development plan](docs/PLAN.md).

## Appearance controls

| Control | Studio | Initial Windows renderer |
| --- | --- | --- |
| Surface, accent, text and border colors | Available | Ember observed on native Friends screen; broader screens pending |
| PNG/JPEG/WebP/BMP wallpaper | Available | PNG loading exercised; visual coverage pending |
| Wallpaper and panel opacity | Available | Applied in runtime probe; visual verification pending |
| Corner rounding scale | Available | Implemented; live verification pending |
| Blur, message spacing and text size | Preview only | Planned |
| Plugins and semantic layout changes | Planned | Planned |

**Save theme** writes `.local/theme.json` and the native configuration under `.local/native/`. The renderer watches theme/config changes while running. **Export native theme** creates `exports/config.json`, `exports/themes/betterpheonix.theme.css`, and an adjacent wallpaper. Keep that directory structure together. **Download JSON** saves the appearance settings; choose the image again when importing on another computer.

## Locate and test Phoenix

```powershell
node scripts/cli.mjs inspect
```

The inspector checks standard Discord installation directories and saves executable metadata and native-candidate SHA-256 hashes under `.local/reports/`. It does not read account or message databases. The tested payload was `%LOCALAPPDATA%\Discord\phoenix-2.0.101321\Discord.exe`; use the path reported on the current machine because Discord updates can change it. Finding an executable does not establish account access or renderer compatibility.

To start another themed session later, close the existing themed instance and use its actual native executable:

```powershell
node scripts/cli.mjs launch --client "$env:LOCALAPPDATA\Discord\phoenix-2.0.101321\Discord.exe" --dry-run
node scripts/cli.mjs launch --client "$env:LOCALAPPDATA\Discord\phoenix-2.0.101321\Discord.exe"
```

Dry-run checks paths and PE format, and refuses recognized Electron or installation bootstrap executables. It starts no client and does not verify rendering. The normal command loads the project-built DLL into the selected client process. The regular Discord installation and shortcuts remain usable. To return to the regular client, quit the themed process and open Discord normally. Local themes can be reset through the studio.

The native renderer is adapted from [Phoenix Themes](https://github.com/sh-ayu/phoenix-themes), pinned to `19233b0dfca14658b2b4787169493660af5a655b`. It uses D3D11 geometry/color heuristics; results need checking against each target build. BetterDiscord/Vencord browser selectors cannot be applied directly to GPUI. Our launcher uses explicit paths and project-local storage. Upstream installation, downloads, shortcuts, Sunbird loading, and access-gate changes are excluded. Runtime observations are retained privately under `.local/reports/`; window screenshots contain the user's own Discord UI and are excluded from git.

## Build and checks

```powershell
node scripts/check.mjs
node --test tests/theme.test.mjs tests/integration.test.mjs
node scripts/smoke-studio.mjs
powershell.exe -NoProfile -File scripts/build-native.ps1 -Test
```

Native compilation needs Visual Studio 2022 Community with C++ x64 tools, a Windows SDK and [Rust Token Killer (`rtk`)](https://github.com/rtk-ai/rtk), which the build script uses to run external commands. Output is `build/native/dist/`, with licence notices. The initial native compilation and three upstream test modes passed; build hashes/results are recorded locally. The PowerShell wrapper has not been verified end to end; the initial build used its equivalent command driver. A fresh checkout must build the native artifacts before launch.

The optional browser check uses an existing Chrome installation, a private project-local temporary profile, and sample data. It checks the controls/save/export flow and both layouts, retains screenshots in `.local/reports/`, then removes that profile. Set `BETTERPHEONIX_CHROME` if Chrome is installed elsewhere. It downloads no browser.

## Project map

```text
src/                  Theme validation, export, storage, local API, client inventory
studio/               Dependency-free theme editor and sample conversation
themes/               Versioned starter theme documents
schema/               Theme JSON schema
scripts/              CLI, syntax check, native build
tests/                Theme contract, API, portable export and inventory tests
vendor/phoenix-themes Pinned, modified native renderer and licence notices
docs/PLAN.md          Scope, architecture, milestones and unresolved work
.local/               Personal theme, imported images, runtime config and receipts
build/native/         Native outputs, private temp and build receipts
exports/              Portable native theme bundle
```

Unaffiliated with Discord. Original BetterPheonix code has no open-source licence selected yet; see [LICENSE](LICENSE). Vendored code retains its own terms in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
