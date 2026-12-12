# Desktop updates

BetterPhoenix checks its official [GitHub releases](https://github.com/Ludoonus/BetterPhoenix/releases) from the native **Updates** page. The updater uses Windows HTTP/JSON APIs; it does not need a browser, Node.js or a background web server.

## Behavior

Automatic checks are enabled by default. While the manager is open, startup checks run when the saved check time is at least a day old. **Check now** checks immediately. Turn off **Check automatically** to use manual checks only. No release means **No published updates yet**, rather than a claimed successful upgrade.

A newer stable release is downloaded into the workspace's `.local/updates/` directory. Every required file must match the release manifest's length and SHA-256 before the app offers **Restart to update**. Save any theme edits first.

The separate helper waits for the current manager to exit, replaces the fixed distribution files, verifies the installed hashes and starts the new manager. A failed replacement keeps the staged update and records an error; completed replacements are rolled back. If Discord holds the renderer DLL open, close the themed client and retry. The updater does not force-close Discord.

Theme documents, images, source files and Discord's installation are outside the replacement list. The workspace and installed app must be on the same physical volume so staging and rollback stay on the chosen project drive.

## Release contract

The builder emits `build/desktop/dist/betterphoenix-update.json`:

```json
{
  "schemaVersion": 1,
  "version": "0.1.0",
  "platform": "windows-x64",
  "files": [
    {
      "path": "betterphoenix.exe",
      "asset": "betterphoenix.exe",
      "bytes": 123456,
      "sha256": "<64 lowercase hexadecimal characters>"
    }
  ]
}
```

The abbreviated example shows one entry. A real manifest must contain all eight fixed files: the manager, native launcher, update helper, renderer DLL and four licence/notice files. Each payload must be an asset of that same GitHub release. The client follows bounded HTTPS redirects to allowed GitHub download hosts and rejects path escapes, duplicate/missing entries, unsupported platforms and hash/length mismatches. Integrity checks are SHA-256 over release assets delivered through HTTPS; they are not a separate code-signing system.

The [release workflow](../.github/workflows/release.yml) builds and tests a tag matching `v<package.json version>`, packages a portable ZIP with npm run package:desktop, and publishes the individual files and manifest required by the updater. Normal main-branch pushes do not create releases. Keep the ZIP and individual assets from the same build. The ZIP is for first-time setup; updates consume the fixed release assets directly. The ZIP includes portable.flag and creates adjacent data on first launch. SHA256SUMS.txt covers the ZIP and individual update assets.

## Back up or roll back a portable install

1. Save your edits. Close BetterPhoenix and the Discord window it launched. Copy the entire extracted folder, including `data`, to a separate backup before updating.
2. Reopen the original copy and choose **Updates → Check now**. When **Restart to update** becomes available, select it once. Wait for the manager to reopen. If a file is in use, close the themed Discord instance and retry.
3. To return to the previous version after a successful upgrade, close both apps. Keep the upgraded folder for recovery. Reopen the complete pre-update backup at its original path and turn off automatic checks while testing. If you moved the folder, save the theme again to refresh the absolute background path. Avoid combining executables and DLLs from different releases.

The helper records its last transaction in `data/.local/updates/apply-last.json`. A completed transaction has phase `complete` and the installed version. The manifest and readme in the root of an extracted ZIP describe the original download. Only the eight files in the update contract are replaced. A pre-update backup is needed for a manual downgrade after successful cleanup.

## Rehearse an upgrade before release

Run on Windows from the checkout with the [desktop build prerequisites](GETTING_STARTED.md#build-from-source).

```powershell
npm run build:desktop
npm run package:desktop
npm run package:check
npm run upgrade:check
```

The [upgrade check](../scripts/check-upgrade.mjs) downloads the published v0.1.4 ZIP from the official release and verifies its pinned length and SHA-256 before extracting it. To use a previously downloaded copy offline, run `npm run upgrade:check -- --previous-zip "D:\Downloads\BetterPhoenix-windows-x64.zip"`. The same checks apply. The test opens temporary windows in a unique portable installation under `build/desktop/verification`.

The published app imports a photo, saves a named theme and turns off automatic checks. The test separately adds Quick CSS, a disabled user package sharing the built-in Oneko ID, and a SQLite setting. These formats were added after v0.1.4. The current production staging code reads local candidate files through a test transport. The published helper must reject a changed byte, accept the restored file and apply the update through the published manager's **Restart to update** button.

The [test-only probe](../native/desktop/upgrade_probe.cpp) checks the visible restarted window and saved controls. The restarted manager must show the saved user package disabled. The test enables that package, checks that it reads and writes its own `localStorage`, then disables it again. It compares all eight installed hashes, user files, plugin data, managed Oneko resources and cleanup results. The check retains failed workspaces for inspection. A passing run writes `build/desktop/releases/upgrade-receipt.json`. The probe stays outside the portable package. This exercise does not test a live download of the candidate through the old manager.

## Verification and remaining scope

Offline tests also cover version ordering, manifest and URL validation, tampering, pending-update retention, locked files and rollback. A live upgrade between two published releases and recovery after a Discord Phoenix update still need separate checks. Automatic desktop updates leave user-installed plugin source files alone.
