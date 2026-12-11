# Getting started

Build BetterPhoenix from source, then use its native Windows desktop manager to edit appearance and launch Phoenix. See [Current support](COMPATIBILITY.md) for the tested scope.

## Requirements

| Task | Requirements |
| --- | --- |
| Build from source | Windows x64, Git, Node.js 22+ with npm, MSVC C++ tools and a Windows SDK with C++/WinRT headers |
| Run the built manager | Windows x64 and the project workspace; no Node.js or browser process is required |
| Apply appearance to Discord | An installed, available native Phoenix client with a compatible D3D11 rendering path |

Obtain build prerequisites from [Node.js](https://nodejs.org/en/download), [Git](https://git-scm.com/downloads) and [Visual Studio Build Tools](https://visualstudio.microsoft.com/downloads/#build-tools-for-visual-studio). Select **Desktop development with C++**, including x64 MSVC tools and a Windows 10/11 SDK. Full Visual Studio and standalone Build Tools are supported.

The builder uses installed tools and downloads nothing. Allow **at least 512 MiB free on the project's physical drive** for compilation; installing Visual Studio requires additional space. There are no npm dependencies to install.

## Build and open the desktop app

```sh
git clone https://github.com/Ludoonus/BetterPhoenix.git
cd BetterPhoenix
npm run build:desktop
npm start
```

The build compiles the desktop manager, renderer and launcher, then runs their checks. Outputs and licence notices are in `build/desktop/dist/`; logs, hashes and the build receipt are in `build/desktop/`.

You can open `build/desktop/dist/betterphoenix.exe` directly after building. The app finds the checkout in its parent directories. If you move the executable, keep its adjacent launcher, renderer and notices together, and supply an existing workspace explicitly:

```powershell
.\betterphoenix.exe --workspace "D:\Projects\BetterPhoenix"
```

This source preview does not include an installer or automatically create a workspace in your user profile.

1. In **Appearance**, choose Ember, Midnight or Moss. Name the theme, use the native color dialogs, and adjust eligible corner rounding.
2. In **Background**, choose or drop an image. Review its preview, filename and dimensions. Adjust background and panel opacity independently.
3. Click **Save theme**. Files are saved locally; the footer separately reports whether a compatible native renderer has applied that revision.
4. Use **Export native theme** to create a portable directory containing the configuration, theme and selected image.

The **Plugins** page lists the first planned ports. A custom-plugin runtime is not included in this build.

## Use the native Windows renderer

### 1. Find an available Phoenix client

Open **Client** and scan the standard installation folders, or browse to your installed native executable. Select the actual x64 executable in the versioned `phoenix-*` directory. The small installation-root bootstrap and `app-*` Electron executable are different clients.

Phoenix access on mobile does not establish Windows availability. BetterPhoenix uses your existing installation and access; it does not download a replacement Discord client or change account eligibility.

The optional command-line inventory is also available:

```sh
npm run inspect
```

### 2. Validate, then launch

Click **Validate files**. This checks the selected executable, renderer and data paths without starting Discord. A successful validation does not establish account access or rendering compatibility.

Click **Launch Phoenix** to save the current theme and start the selected executable with the adjacent renderer loaded. BetterPhoenix does not silently close other Discord sessions. If an older themed instance owns the current renderer session, close that instance yourself before replacing it.

The manager can close after saving: the client-side renderer continues watching the project-local configuration. Reopen the manager to edit again. Ordinary Discord shortcuts and installed executable files remain available.

### 3. Read the native status

| State | Meaning |
| --- | --- |
| Saved locally / offline | Configuration exists, but no fresh compatible session is reporting |
| Applying / parsed | The current revision has been read; it has not been acknowledged in a visible frame |
| Resources ready | Required resources are prepared; visible presentation is still pending |
| Applied | The exact revision reached a successful visible Present/Present1 frame |
| Error | Parsing, image/resource preparation or presentation failed; read the message |

Status expires after five seconds without a valid heartbeat. A minimized/occluded client may be waiting for a visible frame. A presentation receipt verifies the renderer stage; it does not establish correct appearance for every UI element.

### 4. Rebuild without replacing loaded files

The running manager and themed client may hold their EXE/DLL open. Close the relevant instance before rebuilding its default output. To compile and test a separate project-local output:

```sh
node scripts/build-native.mjs --desktop --test --out-dir build/desktop/validation
```

Launch the executable in that alternate output directly if you want to use it. `npm start` uses `build/desktop/dist/`.

The renderer-only command-line flow remains available through `npm run build:native`, `npm run inspect`, and `npm run launch -- --client "ABSOLUTE_NATIVE_EXE" --dry-run`. Its artifacts live separately in `build/native/dist/`.

## Automatic desktop updates

The **Updates** page checks official releases automatically and downloads/verifies newer stable versions in the background. It keeps appearance controls responsive. Use **Restart to update** when a verified update is ready; save theme edits first. See [Updates](UPDATES.md) for preferences, same-volume staging, file-lock recovery and the release format.

## Images and local files

The desktop decodes the complete selected image before accepting it. Source limits are **20 MiB and 32 megapixels**. It applies supported EXIF orientation, preserves transparency and produces a PNG with a longest edge of at most **4096 pixels**. WIC codec availability determines which input formats your Windows installation can read; animated images use their first frame. A rejected replacement keeps the prior selection.

| Location | Contents |
| --- | --- |
| `.local/theme.json` | Saved appearance document, shared with development tooling |
| `.local/assets/` | Normalized images and source-name/dimension metadata |
| `.local/native/config.json` | Renderer settings and requested revision |
| `.local/native/themes/betterphoenix.theme.css` | Generated native palette |
| `.local/native/status.json` | Live renderer session, revision, stages and effective scope |
| `.local/native/phoenix-themes.log` | Renderer diagnostics |
| `build/desktop/` | Desktop artifacts, test logs and build receipt |
| `exports/` | Exported native theme directory |

These directories are ignored by git. Keep an exported bundle's directory structure together. Theme JSON alone does not include image bytes. The desktop loads the shared saved document; JSON import/validation is also available through the development tools:

```sh
npm run validate -- --theme themes/ember.theme.json
npm run export
```

## Optional development studio

The browser studio is retained for development. It is separate from the native desktop product:

```sh
npm run studio
```

Open the printed loopback URL (default `http://127.0.0.1:4317`). Choose another port with `npm run studio -- --port 4318`; stop the foreground server with Ctrl+C. Its sample conversation and preview-only controls do not represent native-client coverage. Its legacy upload route does not provide the desktop's full decoding checks.

For problems, use [Troubleshooting](TROUBLESHOOTING.md). For plugin delivery, see [the roadmap](PLAN.md).
