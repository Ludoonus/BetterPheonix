# Troubleshooting

Start with [Getting started](GETTING_STARTED.md) and [Current support](COMPATIBILITY.md). When reporting a problem, include the source commit, Phoenix build, selected values and the relevant error text.

## The studio port is busy

Another process may already be using port 4317. Choose an available port rather than stopping an unknown process:

```sh
npm start -- --port 4318
```

Then open the URL printed by the studio.

## Node or npm is missing

Install Node.js 22 or newer from [the official download page](https://nodejs.org/en/download), open a new terminal and check `node --version`. npm is included with the standard Node.js installation. There is no dependency-install step for this repository.

## The native build cannot find MSVC or a Windows SDK

Install or modify [Visual Studio / Build Tools](https://visualstudio.microsoft.com/downloads/#build-tools-for-visual-studio) with **Desktop development with C++**, x64 MSVC tools and a Windows SDK. The builder discovers the installed tools; it does not install them.

Run `node scripts/build-native.mjs --help` for supported options. Build logs and the receipt stay under the selected project-local output directory.

## A native output is locked

A running themed instance can hold its DLL open. Close that instance before rebuilding the default output. To run compilation checks without replacing an in-use DLL:

```sh
node scripts/build-native.mjs --test --out-dir build/native/validation
```

The CLI launch path still uses `build/native/dist/`. An alternate check directory does not automatically replace it.

## The selected executable is Electron or an installation bootstrap

Run `npm run inspect` and select the actual native candidate. The small executable at the installation root launches/updates Discord; `app-*` directories can contain Electron. Native payloads use a separate versioned `phoenix-*` directory in the tested installation.

Re-run the inventory after Discord updates. A previously copied path may no longer exist. BetterPheonix does not download a mirror client or force Phoenix access.

## Phoenix is unavailable on this account or device

Confirm the client is available through Discord's own access flow. A native executable on disk, a successful dry-run or mobile Phoenix access does not establish Windows account access. The studio can still be used independently.

## A saved control does not change native Discord

Check whether it is [preview-only or limited](COMPATIBILITY.md#controls), that the selected native process was started through BetterPheonix, and that `.local/native/phoenix-themes.log` records the intended theme.

Save currently confirms local files. It does not provide a native apply receipt. Opacity ranges and rounding scope also have known mismatches; do not assume every slider value is supported just because the preview changes.

## A background loads in the preview but fails natively

The browser and Windows WIC decoder can support different codecs. Try an ordinary PNG or JPEG under the current 20 MiB upload limit and within the native decoder's 8192-pixel-per-axis bound. Animated images use a static frame; orientation and transparency have known gaps. A decode log alone does not prove correct compositing.

If a replacement fails, reselect a known-good background or remove it and save. Current retry/last-good recovery is incomplete; the next quality milestone addresses it. Do not submit personal photos in bug reports—format, dimensions, settings and an error are usually enough to begin diagnosing the issue.

## Where are settings and logs?

| Location | Contents |
| --- | --- |
| `.local/theme.json` | Saved appearance document |
| `.local/assets/` | Imported personal images |
| `.local/native/` | Native configuration, generated CSS and renderer log |
| `.local/reports/` | Client inventory and optional verification reports |
| `build/native/` | Compiled output and build receipt |
| `exports/` | Generated native bundles |

These locations are ignored by git. Share only the relevant diagnostic lines and remove personal content from screenshots or paths.

## Return to an ordinary Discord session

Quit the themed instance and launch Discord through its normal shortcut. The launcher does not replace that shortcut or patch the installed executable. To stop a foreground studio, use Ctrl+C in its terminal.
