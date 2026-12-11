# Getting started

This guide covers the current source groundwork and native Windows renderer. The lightweight native desktop manager is the next interface milestone. The browser studio is optional internal development tooling, not the planned product UI. Native support and planned features are listed in [Current support](COMPATIBILITY.md).

## Requirements

| Path | Requirements |
| --- | --- |
| Studio | Git, Node.js 22+ with npm, a modern browser |
| Native renderer | Windows x64, an available Discord Phoenix client, Visual Studio C++ x64 tools and a Windows 10/11 SDK |
| Browser smoke check | An existing Chrome installation; optional |

The studio has no npm dependencies. The build script uses installed tools and downloads nothing. Allow **at least 512 MiB free on the project's physical drive** for the native build; installing Visual Studio itself requires additional space. Keep your checkout and build outputs on a drive with sufficient room.

Obtain prerequisites from [Node.js](https://nodejs.org/en/download), [Git](https://git-scm.com/downloads) and [Visual Studio Build Tools](https://visualstudio.microsoft.com/downloads/#build-tools-for-visual-studio). For native compilation, select **Desktop development with C++**, including x64 MSVC tools and a Windows SDK. Full Visual Studio and standalone Build Tools installations can both be discovered.

## Optional development prototype

Clone the repository into the workspace you intend to keep:

```sh
git clone https://github.com/Ludoonus/BetterPheonix.git
cd BetterPheonix
node --version
npm start
```

Open **http://127.0.0.1:4317**. No `npm install` or package-manager cache setup is required.

1. Choose **Ember**, **Midnight** or **Moss** as a starting point.
2. Adjust the palette and select a supported local background if desired.
3. Click **Save theme** to prepare the native configuration.

The conversation is sample content. The studio does not log in to Discord. Preview-only controls affect this sample; the [compatibility table](COMPATIBILITY.md) explains which controls have native implementations.

To use a different port:

```sh
npm start -- --port 4318
```

Stop the foreground studio with **Ctrl+C**. It listens on loopback, for use on the same computer.

## Use the native Windows renderer

### 1. Confirm that Phoenix is available

The legacy Electron client is a different executable. Access to Phoenix on another platform does not establish Windows availability. BetterPheonix does not override account access or download a replacement Discord build.

From PowerShell in the repository:

```powershell
npm run inspect
```

The inventory distinguishes Electron, installation bootstraps and native candidates. It records native-candidate hashes in `.local/reports/client-inventory.json`. A candidate is not yet a compatibility guarantee.

### 2. Build the renderer

```powershell
npm run build:native
```

The builder discovers installed MSVC and Windows SDK locations, compiles the native code, and runs its checks. It places `betterpheonix-native.exe`, `phoenix-themes.dll` and licence notices in `build/native/dist/`. A build receipt records tool versions and artifact hashes under `build/native/`.

No RTK wrapper, Developer Command Prompt or machine-specific installation path is required by the public setup flow. The PowerShell compatibility wrapper delegates to the same Node builder:

```powershell
.\scripts\build-native.ps1 -Test
```

If an existing themed instance holds an output DLL open, close that instance before replacing the default artifacts. To validate a build in a separate project-local directory:

```powershell
node scripts/build-native.mjs --test --out-dir build/native/validation
```

That alternate output is for validation; the normal CLI launch path uses `build/native/dist/`.

### 3. Select and validate the actual native executable

Copy the absolute native executable path from the inventory, then run:

```powershell
$phoenix = Read-Host "Paste the native Discord.exe path from the inventory"
npm run launch -- --client "$phoenix" --dry-run
```

Use the executable inside the installed native `phoenix-*` directory, not the small installation-root bootstrap or an `app-*` Electron executable. The versioned path can change after Discord updates.

Dry-run checks files, x64 PE format, the DLL and the data directory. It starts no client and does not verify account access or rendering.

### 4. Launch a themed instance

Close an older themed instance before starting another one. BetterPheonix will not silently stop your running Discord sessions.

```powershell
npm run launch -- --client "$phoenix"
```

The command prepares the saved theme and starts the selected client with the project-built renderer loaded. It does not patch the installed executable or replace the normal Discord shortcut.

Keep the studio open to edit and save. The renderer watches theme/config changes, but the current save response acknowledges files rather than a fully verified native frame. Use [Current support](COMPATIBILITY.md) and [Troubleshooting](TROUBLESHOOTING.md) to interpret the result accurately.

### 5. Return to the regular client

Quit the themed instance and open Discord through its normal shortcut. Your regular installation and launch path remain available. BetterPheonix settings stay in the checkout until you remove them.

## Save, import and export

| Action | Output / behavior |
| --- | --- |
| Save theme | `.local/theme.json`, `.local/native/config.json` and `.local/native/themes/betterpheonix.theme.css` |
| Download JSON | Appearance settings; image bytes are not embedded |
| Import JSON | Loads settings; a missing image must be selected again |
| Export native theme | `exports/config.json`, `exports/themes/betterpheonix.theme.css` and an adjacent wallpaper when selected |

Keep the exported directory structure together. A downloaded theme JSON alone is not a portable image bundle.

CLI export and validation:

```sh
npm run validate -- --theme themes/ember.theme.json
npm run export
```

## Local data

`.local/` holds personal settings, imported images and private diagnostics. `build/` holds compiled output and build receipts. `exports/` holds generated bundles. All three are excluded from git.

Do not publish the browser prototype as the product's interface. Keep personal photos and live account screenshots out of committed assets; add genuine native desktop screenshots only when that interface exists.

For problems, use [Troubleshooting](TROUBLESHOOTING.md). For the planned plugin platform and first ports, see [the roadmap](PLAN.md).
