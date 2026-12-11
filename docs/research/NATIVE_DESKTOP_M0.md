# Native desktop M0 checkpoint

Date: 2026-12-10, America/New_York. This records the first native desktop implementation; it does not close M0 or establish plugin compatibility.

## Runtime and toolkit decision

The first manager uses the existing native C++ toolchain with Win32 controls, GDI+ preview, Windows WIC image codecs and C++/WinRT JSON. This keeps the release executable independent of a bundled browser, webview, JavaScript runtime, localhost server or newly downloaded framework. A Rust host remains a future architecture option; the user's native-desktop requirement does not require rewriting the already working C++ renderer.

The interface contains Appearance, Background, Plugins, Client and Updates pages. It uses native color/file dialogs, a real image preview, persisted settings and the adjacent launcher. There is no mock Discord conversation or marketing-page layout. The plugin page lists researched priorities until the host exists.

## Repeatable checks

Run `npm run build:desktop` on Windows with the installed MSVC/SDK toolchain. It builds the manager and renderer, then checks:

- **72 native model/image assertions:** the same 22 JSON fixture cases used by JavaScript; Unicode roundtrip; bounds/validation; complete WIC decode; EXIF rotation; long-edge resize; malformed stored assets; portable export; last-good persistence; native identity/revision freshness.
- **42 owned-window assertions:** launch the real EXE, change preset/name/rounding, save, switch pages, import a BMP through the normal asynchronous CLI import callback, save normalized metadata, reject a malformed replacement while keeping the previous image, remove/save, inspect the bounded client inventory and close cleanly. It controls only its child PID/window. It does not launch Discord or automate file/color dialogs.
- **Renderer contracts:** existing unit modes and the added control/image replacement suite, including zero opacity and retained resource generations.

The smoke initially caught missing Common Controls v6 manifest/resource-tool discovery and an invalid cross-process synthetic HDROP test. The production app now embeds its manifest. The smoke uses `--import-image` with the same callback as the picker/drop path; it does **not** claim actual Explorer drag/drop coverage.

The latest integrated workstation smoke measured **63 ms** to a visible window and **18,264 KiB** working set after its actions. The manager executable is **694,272 bytes** in that build. These are development measurements from one run, not idle baselines, percentiles or performance guarantees. Build receipts retain the tool versions, logs and artifact hashes.

The updater suite adds **86 offline assertions** covering release/manifest constraints, hashes, cancellation and prior-stage retention. The actual native Updates page also reached the official endpoint and reported no published stable update. The file-promotion/rollback suite passes **240 assertions**, including successful replacement, full/partial rollback, actual locks, hash rejection and untouched user-data sentinels; a real upgrade between two published releases remains a distinct acceptance case.

Live-renderer probing established that this installed client is recoloring quads and decoding the test image, but its swapchain/Present path has not yet been intercepted. Status correctly remains resources-ready. Final native presentation and wallpaper appearance are still unresolved; no presented result is claimed from this probe.

## Honest scope

The desktop decoder and native transactional resources repair the first image-handling defects. The optional browser prototype retains its older signature-only upload endpoint. Native presented status verifies a pipeline stage, not all visual semantics.

Still required: broader native Friends/chat/settings/menu/media visual cases; resize/DPI/keyboard checks; actual Explorer drop and clipboard/cancellation UX; fit/focal editing; full color-profile handling; executable fingerprint/capability negotiation; packaged first-run/install flow. M1 custom-plugin work can proceed as a narrow overlay slice after the live status foundation is verified; the requested trio is not implemented here.
