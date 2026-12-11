# Getting started

Download the precompiled Windows app, extract it, and open BetterPhoenix. See [Current support](COMPATIBILITY.md) for the preview's tested scope.

## Download and first launch

1. **[Download BetterPhoenix-windows-x64.zip](https://github.com/Ludoonus/BetterPhoenix/releases/latest/download/BetterPhoenix-windows-x64.zip)** from the [official releases](https://github.com/Ludoonus/BetterPhoenix/releases). The release page includes checksums and notes.
2. Extract the **entire ZIP** into a folder you can write to, on the drive where you want to keep the app and settings.
3. Open **betterphoenix.exe** in that extracted folder.

This is a portable app: no installer, Node.js, Git, developer tools or embedded browser runtime is required. First launch creates an adjacent **data** folder. Keep all extracted program files together and preserve data when moving or updating the app.

The preview binaries are unsigned. Review the official release and its published checksum before deciding to run a downloaded executable.

## Requirements

| Use | Requirements |
| --- | --- |
| Open the portable manager | Windows 10/11 x64 and a writable extracted app folder |
| Apply appearance to Discord | Your existing native Windows Phoenix client and account access; compatible rendering is still experimental |
| Build from source | Git, Node.js 22+, installed x64 MSVC C++ tools and a Windows SDK with C++/WinRT headers |

The manager can edit and export themes independently of Discord. Phoenix mobile access does not establish Windows availability. The app uses your installed client and does not download a replacement Discord build or change account eligibility.

## Make it yours

1. In **Appearance**, start with Ember, Midnight or Moss, name the theme and choose palette colors using the native dialogs.
2. In **Background**, choose or drop a local image. Review its thumbnail, source name and dimensions, then set background and panel opacity.
3. Click **Save and apply**. The footer distinguishes saved files from live native renderer status.
4. Use **Export theme** to create a portable theme directory containing its configuration and selected image.

Images are fully decoded before acceptance, with source limits of **20 MiB / 32 megapixels**. Supported EXIF orientation is applied and output is a PNG with a longest edge of at most **4096 pixels**. Input formats depend on available Windows WIC codecs; animated images use their first frame. Invalid replacements keep the prior image.

The **Plugins** page lists Oneko, SpotifyControls and SpotifyCrack as planned priorities. The plugin runtime is not included in this preview. Native wallpaper presentation and the wider visual matrix are still being repaired; image import success does not establish native compositing. [Current support](COMPATIBILITY.md) records the distinction.

## Use the native Windows renderer

### 1. Find your installed native client

Open **Client** and scan the standard installation folders, or browse to your installed executable. Choose the x64 native payload in the versioned phoenix directory. The inventory labels bootstraps, Electron and native candidates separately. Re-scan after Discord updates if a selected path disappears.

### 2. Validate and launch

Click **Validate files** to check the executable, renderer and data paths without starting Discord. Click **Launch Phoenix** to save the current theme and request a themed instance.

Close an older themed instance before replacing it. BetterPhoenix does not silently stop Discord sessions or replace the ordinary Discord shortcut. Its manager can close after saving; the client-side renderer keeps watching that workspace's theme files.

### 3. Understand native feedback

| State | Meaning |
| --- | --- |
| Saved locally / offline | Files exist, but no fresh compatible session is reporting |
| Applying / parsed | The requested revision was read; visible presentation is unverified |
| Resources ready | Resources are prepared; a verified visible frame is still pending |
| Applied | That exact revision reached the supported visible-frame acknowledgement path |
| Error | A preparation or application stage failed; read the message |

Status expires after five seconds without a valid heartbeat. Minimized/occluded or unsupported render paths cannot acknowledge a new visible frame. The current tested client still has an unresolved presentation-path gap. A presentation receipt also does not prove every UI element matches its intended role.

To return to ordinary Discord, quit the themed instance and open Discord using its normal shortcut.

## Updates and your data

The **Updates** page checks official releases automatically and stages newer stable versions after hash verification. **Check now** runs a manual check. Save edits, then choose **Restart to update** when offered. See [Updates](UPDATES.md) for the exact behavior and file-lock recovery.

Portable releases use the adjacent data directory as their workspace. Source launches through npm use the checkout as their workspace. Paths below are relative to that workspace:

| Location | Contents |
| --- | --- |
| .local/theme.json | Saved appearance document |
| .local/assets/ | Normalized backgrounds and source-name/dimension metadata |
| .local/native/ | Renderer settings, generated palette, live status and diagnostics |
| .local/updates/ | Update preferences, verified staging and update receipts |
| exports/ | Exported native theme directory |

Updates replace the fixed program files and preserve the workspace. Keep an exported bundle's directory structure together; theme JSON alone does not contain image bytes. A portable uninstall consists of closing BetterPhoenix and its themed Discord instance, then removing the extracted folder; copy data elsewhere first if you want to retain settings and photos.

Advanced users can select an existing workspace on the same physical volume explicitly:

```powershell
.\betterphoenix.exe --workspace "D:\MyWorkspace"
```

## Build from source

Install [Node.js 22+](https://nodejs.org/en/download), [Git](https://git-scm.com/downloads) and [Visual Studio / Build Tools](https://visualstudio.microsoft.com/downloads/#build-tools-for-visual-studio) with **Desktop development with C++**, x64 MSVC tools and a Windows SDK with C++/WinRT headers.

The builder uses installed tools and downloads nothing. Allow at least **512 MiB free on the physical project drive** for compilation; Visual Studio installation requires additional space. No npm dependency-install step is needed.

```sh
git clone https://github.com/Ludoonus/BetterPhoenix.git
cd BetterPhoenix
npm run build:desktop
npm start
```

The build checks the native manager, image/model layer, updater/rollback, actual manager window, renderer contracts and launcher guards. Files and notices are in build/desktop/dist; receipts and logs are in build/desktop. npm start supplies the checkout workspace explicitly, preserving existing source-workspace settings.

Create a portable ZIP and checksums:

```sh
npm run package:desktop
```

The package is build/desktop/releases/BetterPhoenix-windows-x64.zip. It includes portable.flag, which makes the manager use adjacent data even if extracted beneath a checkout.

If an app or client holds an output executable/DLL open, close the relevant instance or validate a separate project-local output:

```sh
node scripts/build-native.mjs --desktop --test --out-dir build/desktop/validation
```

Launch the executable from that alternate output explicitly. npm start uses build/desktop/dist. The renderer-only CLI remains available through npm run build:native, npm run inspect and npm run launch.

## Optional development studio

```sh
npm run studio
```

Open its printed loopback URL (default http://127.0.0.1:4317), and stop the foreground process with Ctrl+C. This browser prototype is development tooling. Its legacy upload endpoint lacks the native desktop decoder's full checks, and its sample conversation does not establish native-client behavior.

For problems use [Troubleshooting](TROUBLESHOOTING.md). For the plugin platform see [the SDK design](PLUGIN_PLATFORM.md).
