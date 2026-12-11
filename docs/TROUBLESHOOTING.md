# Troubleshooting

Start with [Getting started](GETTING_STARTED.md) and [Current support](COMPATIBILITY.md). When reporting a problem, include the source commit, Phoenix build, selected values and the relevant error text.

## The desktop executable is missing

Download **BetterPhoenix-windows-x64.zip** from the [official release](https://github.com/Ludoonus/BetterPhoenix/releases/latest), extract the entire ZIP and open betterphoenix.exe. Keep the renderer, launcher, helper, notices and portable.flag beside it. Developer builds use npm run build:desktop.

## First launch or the data folder fails

Extract into a folder you can write to. Portable mode creates adjacent data and rejects redirected data folders; move the app and its data together when changing location. The --workspace option deliberately overrides portable discovery. See [first launch](GETTING_STARTED.md#download-and-first-launch) for setup.

## The development studio port is busy

Another process may already be using port 4317. Choose an available port rather than stopping an unknown process:

```sh
npm run studio -- --port 4318
```

Then open the URL printed by the studio.

## Node or npm is missing during a source build

The precompiled app does not need Node.js. For source tools, install Node.js 22 or newer from [the official download page](https://nodejs.org/en/download), open a new terminal and check `node --version`. npm is included with the standard Node.js installation. There is no dependency-install step for this repository.

## The native build cannot find MSVC or a Windows SDK

Install or modify [Visual Studio / Build Tools](https://visualstudio.microsoft.com/downloads/#build-tools-for-visual-studio) with **Desktop development with C++**, x64 MSVC tools and a Windows SDK. The builder discovers the installed tools; it does not install them.

Run `node scripts/build-native.mjs --help` for supported options. Build logs and the receipt stay under the selected project-local output directory.

## A native output is locked

A running themed instance can hold its DLL open. Close that instance before rebuilding the default output. To run compilation checks without replacing an in-use DLL:

```sh
node scripts/build-native.mjs --desktop --test --out-dir build/desktop/validation
```

`npm start` opens `build/desktop/dist/betterphoenix.exe`. An alternate check directory does not automatically replace it; launch that executable explicitly. The renderer-only CLI uses `build/native/dist/`.

## The selected executable is Electron or an installation bootstrap

Use the manager’s **Client** page to scan or browse for the actual native candidate. Source users can also run `npm run inspect`. The small executable at the installation root launches/updates Discord; `app-*` directories can contain Electron. Native payloads use a separate versioned `phoenix-*` directory in the tested installation.

Re-run the inventory after Discord updates. A previously copied path may no longer exist. BetterPhoenix does not download a mirror client or force Phoenix access.

## Phoenix is unavailable on this account or device

Confirm the client is available through Discord's own access flow. A native executable on disk, a successful dry-run or mobile Phoenix access does not establish Windows account access. The native manager can still edit and export themes independently.

## A saved control does not change native Discord

Check whether it is [preview-only or limited](COMPATIBILITY.md#controls), that the selected native process was started through BetterPhoenix, and that `.local/native/phoenix-themes.log` records the intended theme.

Read the desktop footer and `.local/native/status.json`. Offline means no fresh compatible session; applying/resources-ready means the exact revision has not reached a visible frame yet. Bring the themed client into view if minimized or occluded. An error retains its diagnostic message. The receipt establishes presentation, while palette heuristics and eligible rounding still have limited scope.

## A background loads in the preview but fails natively

Use the desktop picker or drop a local image. It fully decodes sources up to 20 MiB / 32 megapixels, handles supported EXIF orientation and normalizes to PNG with a longest edge of 4096 pixels. Try PNG/JPEG if a Windows codec is unavailable. Animated images use their first frame. A decode log alone does not prove correct native compositing.

A failed replacement keeps the prior valid selection/resources. Re-select the same file after fixing it, or remove the background and save. Do not submit personal photos in bug reports—format, dimensions, settings and an error are usually enough to begin diagnosing the issue.

## Where are settings and logs?

| Location | Contents |
| --- | --- |
| `.local/theme.json` | Saved appearance document |
| `.local/assets/` | Imported personal images |
| `.local/native/` | Native configuration, generated CSS and renderer log |
| `.local/reports/` | Client inventory and optional verification reports |
| `build/desktop/` | Desktop/renderer output, tests and receipt |
| `build/native/` | Renderer-only output and receipt |
| `exports/` | Generated native bundles |

These locations are ignored by git. Share only the relevant diagnostic lines and remove personal content from screenshots or paths.

## Return to an ordinary Discord session

Quit the themed instance and launch Discord through its normal shortcut. The launcher does not replace that shortcut or patch the installed executable. To stop a foreground studio, use Ctrl+C in its terminal.
