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
2. In **Background**, choose or drop a local image, or use **Ctrl+V** to paste a PNG or bitmap. **Ctrl+Z** restores the last image and its crop after replacement or removal.
3. Choose **Fill** to cover the window or **Fit** to show the whole image. Drag the image or press **Ctrl + arrow keys** to move it. **Zoom** goes from 100% to 400%. If the picture already fits along an axis, zoom in to move it along that axis. **Reset crop** returns to centered Fill. Switching modes also resets zoom and position.
4. Start with background opacity at 100% and panel opacity at 40% to see the image through chat. Raising panel opacity makes text easier to read. To hide the image everywhere, remove it.
5. Choose **Save and apply**. The footer distinguishes saved files from live native renderer status.
6. Use **Export theme** to create a portable theme directory. Keep the configuration and image together to preserve placement.

The preview shows image framing. It uses the connected window's proportions when available and starts at 16∶9 otherwise. Opacity and panel colors are easiest to judge in Phoenix itself.

Images are fully decoded before acceptance, with source limits of **20 MiB / 32 megapixels**. Supported EXIF orientation is applied and output is a PNG with a longest edge of at most **4096 pixels**. Input formats depend on available Windows WIC codecs; animated images use their first frame. Invalid replacements keep the prior image.

## Quick CSS and plugins in the new preview

These controls are in the current source build. Earlier downloads may have different labels and fewer features.

Open **Quick CSS** to paste a snippet, choose **Import CSS**, or drop a local UTF-8 CSS file up to 512 KiB. Select **Save and apply**. To change the chat and accent colors, try this snippet.

```css
:root {
  --background-primary: #182033;
  --accent-color: #ff9768;
}
```

Overrides sit above your Appearance palette. **Clear CSS** and save to return to that palette. Import copies the text into the editor and leaves the original file unchanged. The editor reports mapped colors and skipped rules or variables. It reads supported opaque color variables under `:root` and `html`. It does not fetch imports, follow external edits or apply arbitrary layout selectors. A failed save preserves the previous theme.

### Style a plugin panel

With [SpotifyControls](LOCAL_PLUGINS.md#install-a-vencord-plugin) running and the player visible, paste this into **Quick CSS**. The player should turn teal, with mint controls and a gold Pause icon.

```css
#vc-spotify-player {
    background-color: #152c32;
    --interactive-icon-default: #81e8cf;
    --text-strong: #ffe3a3;
}
#vc-spotify-player [aria-label="pause"] {
    color: #ffe3a3 !important;
}
```

Pause typing for a quarter of a second to preview a valid edit. **Save and apply** keeps the source across restarts and applies any Phoenix palette changes. **Clear CSS** removes the preview. Save again to keep the defaults. If the editor reports an incomplete rule, finish the rule or undo the edit. The previous valid preview stays active.

Rules can target any [supported plugin panel or menu](VENCORD_COMPAT.md#quick-css-on-plugin-panels). Use a plugin-specific class or ID to limit the scope. The editor counts selectors sent to plugins. A selector can match zero elements on the current screen.

To reveal the buttons only when the pointer is over the player, go to **Plugins → SpotifyControls → Settings** and enable **Show controls on hover**. This is the plugin’s own setting. To brighten the cover on hover, add these optional rules.

```css
#vc-spotify-album-image { transition: filter 160ms ease-out; }
#vc-spotify-album-image:hover { filter: brightness(135%); }
```

### Start a plugin

1. Start Discord Phoenix normally and leave its window visible. You can also open BetterPhoenix first.
2. Open **Plugins**. When you see **Plugins ready**, select **Oneko** and choose **Enable**. You can skip **Connect Phoenix** for plugins.
3. Bring Phoenix to the foreground and move the pointer inside the window. The cat follows without intercepting clicks. Minimize BetterPhoenix to keep plugins running. Closing it stops them.

If several clients are open, use **Client → Advanced** to select one. If the same build has two active processes, leave just one visible. **Find again** clears a manual selection. After an update, BetterPhoenix checks for the new installation when it sees the new window. To troubleshoot, restore minimized windows and check the selected version.

Automatic overlays need a complete x64 installation in a recognized Windows Discord channel and a visible native Phoenix window. A file picked outside the inventory cannot receive an automatic overlay. A theme connection in this profile takes precedence. If it conflicts with a manual selection, choose the connected client or **Find again**. To suppress plugin windows for one run, start `betterphoenix.exe --no-plugin-windows`. Enabled scripts still run.

Built-in code is restored from the executable under `data/.local/bundled/`. For [multi-file JavaScript plugins](LOCAL_PLUGINS.md#try-a-folder), drop the folder containing `plugin.json` or `manifest.json` onto BetterPhoenix. To install a trusted `.plugin.js` file, choose **Add plugin...** or drop the file onto the manager. Choose **Enable** when you are ready. Try [WelcomeBack and Local clock](LOCAL_PLUGINS.md). Each enabled JS plugin has its own worker. Workers run under your account. Native DLLs run inside the manager.

For the latest source build, drop a Vencord plugin folder onto the manager or use **Plugins → Add plugin...** to choose `index.ts`, `index.tsx` or a BetterDiscord `.plugin.js` file. The manager imports locally and leaves the plugin disabled. Read [plugin setup and current limits](LOCAL_PLUGINS.md#install-a-vencord-plugin) before enabling it.

## Use the native Windows renderer

### 1. Find your installed native client

Open **Client**. BetterPhoenix looks for complete Windows x64 Phoenix installations at startup. It prefers an open copy, then a previously connected version, then the newest usable version. Choose **Find again** after an update. Open **Advanced** to select another installation or locate the application manually.

### 2. Connect

Quit Discord if it is already running, then choose **Connect Phoenix**. This saves your theme and starts the selected client. **Advanced → Check files** checks the selected files without launching Discord. Older releases call these actions **Launch Phoenix** and **Validate files**.

To use Discord without a theme, quit Discord from the system tray and choose **Open Discord normally**. Enabled plugins can still appear while the manager is open. This starts the selected installed Phoenix client directly and leaves saved settings alone. For a custom location outside the detected installations, use your Discord shortcut.

The normal Discord shortcut stays unchanged. The renderer can keep watching saved appearance files after the manager closes. Plugins require the manager.

### 3. Understand native feedback

| State | Meaning |
| --- | --- |
| Plugins ready | The manager found a visible window for overlays. Each plugin may have other requirements, such as active music. |
| Waiting for Phoenix | Restore the selected native client or check the version under Client. |
| Choose a client | Several clients are open. Select one under Client → Advanced. |
| Theme off | No theme renderer is reporting in this profile. Plugins can still run. |
| Overlays off | Plugin windows are disabled for this run. |
| Connected | Phoenix is reporting status. Check the footer after saving. |
| Theme loaded | The renderer read the saved revision. Check the visible result in Discord. |
| Theme unavailable | The renderer rejected the change. The footer gives more details. |

A connection expires after five seconds without a valid heartbeat. Phoenix 2.0.101321 can keep the previous colors on screen even after loading new ones. On that build, **Save and apply** briefly changes the width of an eligible window by two pixels and restores it. If the colors stay unchanged, restore the window from maximized or snapped mode and resize it once. If the picture is hidden behind chat, lower panel opacity. See [test results and limits](IMPLEMENTATION_STATUS.md).

To return to ordinary Discord, quit the themed instance and choose **Open Discord normally** on the Client page.

## Updates and your data

The **Updates** page checks official releases automatically and stages newer stable versions after hash verification. **Check now** runs a manual check. Save edits, then choose **Restart to update** when offered. See [Updates](UPDATES.md) for the exact behavior and file-lock recovery.

Portable releases use the adjacent data directory as their workspace. Source launches through npm use the checkout as their workspace. Paths below are relative to that workspace:

| Location | Contents |
| --- | --- |
| .local/theme.json | Saved appearance document |
| .local/assets/ | Normalized backgrounds and source-name/dimension metadata |
| .local/native/ | Renderer settings, generated palette, live status and diagnostics |
| .local/quick.css | Quick CSS rules |
| .local/plugins.sqlite3 | Plugin settings and activation state |
| plugins/ | User-installed scripts and packages |
| .local/updates/ | Update preferences, verified staging and update receipts |
| exports/ | Exported native theme directory |

Updates replace the fixed program files and preserve the workspace. Before updating, close both apps and [back up the whole portable folder](UPDATES.md#back-up-or-roll-back-a-portable-install). Keep an exported bundle's directory structure together; theme JSON alone does not contain image bytes. A portable uninstall consists of closing BetterPhoenix and its themed Discord instance, then removing the extracted folder; copy data elsewhere first if you want to retain settings and photos.

Advanced users can select an existing workspace on the same physical volume explicitly:

```powershell
.\betterphoenix.exe --workspace "D:\MyWorkspace"
```

## Build from source

Install [Node.js 22+](https://nodejs.org/en/download), [Git](https://git-scm.com/downloads) and [Visual Studio / Build Tools](https://visualstudio.microsoft.com/downloads/#build-tools-for-visual-studio) with **Desktop development with C++**, x64 MSVC tools and a Windows SDK with C++/WinRT headers. The desktop build also needs LLVM with `clang-cl.exe` in `C:\Program Files\LLVM\bin` for QuickJS-NG.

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
npm run package:check
```

With exactly one visible native Phoenix window, run `npm run package:check -- --live-plugins` to [check the packaged Oneko overlay](LOCAL_PLUGINS.md#verify-changes) in a disposable profile. This optional test briefly displays the cat.

For a release build, also run the [upgrade rehearsal](UPDATES.md#rehearse-an-upgrade-before-release) against the published Windows app.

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
