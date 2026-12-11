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

## Verification and remaining scope

Offline tests exercise version comparison, no-release responses, manifest and URL validation, staged hashes, tampering, prior-pending retention and preference persistence. The native window smoke covers the Updates page without reaching the network. An actual upgrade between published releases must be recorded separately from these checks.

Custom-plugin updates will use the addon registry, version/capability checks and per-plugin rollback once M1 exists. The desktop updater does not claim to update unimplemented BetterDiscord/Vencord plugin ports.
