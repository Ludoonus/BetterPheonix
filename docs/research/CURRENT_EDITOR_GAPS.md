# Current editor and photo workflow audit

As of **2026-12-10, America/New_York**. This report covers the existing source and one isolated API reproduction. It does not claim that a new upload implementation has shipped.

## Reproduced defect

The image endpoint accepts a 24-byte buffer consisting of the PNG signature and zero bytes. The upload returns **201**, and saving a theme referencing it returns **200**. It has no valid image chunks or usable dimensions. This is a concrete case where the studio reports acceptance without establishing that the image can display.

The reproduction used a temporary project-local root and the exported studio server on a separate loopback port. It did not change the running client's theme or inspect the user's photos. Raw results are retained privately at `.local/research/editor-audit/reproduction.json`; disposable files were removed.

Relevant source: `src/server.mjs` → `imageType`, `body`, `/api/wallpaper`, `/api/theme`; `src/storage.mjs` → `resolveAsset`, `saveTheme`.

## Findings

| Area | Source-observed behavior | Required change |
| --- | --- | --- |
| Image acceptance | Signature sniffing, byte limit and content hash; no complete decode | Decode before committing an asset; return dimensions, orientation, format and a stable error |
| Selection feedback | Picker and a footer message; no filename, image card or dimensions | Show thumbnail, filename, dimensions, size and upload/validation state beside the picker |
| Loading | Preview switches its CSS URL after the HTTP response | Wait for a decodable image and retain the previous preview on failure |
| Progress | No progress indication or cancellation | Report preparing/uploading/decoding/ready/applying stages; permit cancellation and replacement |
| Retry | File input resets only after success | Reset in `finally`; selecting the same file after failure must work |
| Busy behavior | Global guard returns silently; only footer buttons reflect it | Make pending work explicit; disable, queue or replace conflicting actions predictably |
| Framing | Preview uses centered cover; no framing controls | Add supported fit/focal controls through the same document/renderer contract; report unavailable options |
| Input methods | File picker only | Add keyboard-accessible drop target and paste support, with identical validation |
| Image replacement | New assets accumulate without an asset-management model | Track referenced assets; keep undo/last-good versions; remove disposable derived data after successful replacement |
| Apply status | Save acknowledges filesystem writes | Native host must acknowledge the exact revision and image hash, or report offline/rejected/timed out |
| Runtime status | Historical observation summary is displayed | Separate previously tested build from live connected session and negotiated capabilities |
| Preview controls | Blur, density and font size change preview settings only | Keep these distinct from native settings until native capabilities are implemented |
| Panel opacity | Preview applies it only when a wallpaper exists | Define and explain its dependency; align native ranges and actual compositing semantics |
| Import/export | Theme JSON references project assets; native export copies one image | Provide portable bundle import/export and explicit missing-asset recovery |

Relevant source: `studio/app.mjs` → `action`, `renderPreview`, wallpaper/change handler, save/import handlers and initial state rendering; `src/theme.mjs` → validation/native compiler; `src/storage.mjs` → export.

## Why current tests were insufficient

The API test checked that bytes could be uploaded, saved, served and exported. It did not prove that the image decoded in the browser or native renderer. The browser smoke test checked the background URL assignment and save/export flow. It did not establish native pixel output. Native unit modes exercised font configuration rather than all exposed theme controls.

Those checks remain useful for their narrow purpose. Completion now requires decoding assertions, shared control-boundary cases, a host acknowledgement and native visual observations.

## First implementation acceptance set

1. Valid PNG, JPEG and supported WebP decode; corrupted/truncated images are rejected before selection becomes active.
2. Rotated JPEG metadata produces the same orientation in thumbnail, preview, export and native output.
3. Byte and decoded-pixel limits are enforced before expensive full-size work. Proposed initial bounds: 20 MiB input, 32 megapixels decoded, and a normalized derivative capped at 4096 pixels on the long edge; measure and revise these defaults on the target device.
4. A failed or cancelled replacement leaves the last good background intact; the same file can be retried immediately.
5. Filename, dimensions, thumbnail, loading state and actionable error appear inline and are keyboard accessible.
6. Every supported framing setting persists, survives restart and has matching native behavior. Unsupported options remain disabled with a reason.
7. Save reports `saved`, `applying`, `applied`, `host offline`, or `rejected`; only a matching native receipt permits `applied`.
8. Removing the background is acknowledged by the host and removes its native resource on the next safe frame.
9. Large real photos, transparency, malformed headers, missing assets, repeated replacement and apply failure are tested in addition to small fixtures.
10. Applying a theme does not recolor avatars, attachments, emoji, video or other user content unintentionally.

The native-side range, rounding and wallpaper constraints are documented separately in [CURRENT_NATIVE_GAPS.md](CURRENT_NATIVE_GAPS.md). The implementation sequence and task IDs are in [PLAN.md](../PLAN.md).
