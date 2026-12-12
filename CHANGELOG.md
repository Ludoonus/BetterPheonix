# Changelog

## Unreleased

- Rehearse upgrades from the public v0.1.4 archive before publishing. Retire the temporary updater after a confirmed restart and preserve unrelated files.

- Add trusted `.plugin.js` files from the Plugins page. Search and reload installed plugins, save settings and display manager notices. Remove a script with a backup and undo the last removal.
- Run each enabled script in its own worker. Re-enable existing third-party packages once after upgrading.

- Find completed Phoenix installations automatically and start Discord with or without the theme.
- Paste or drop an image, drag to reposition it, switch between Fill and Fit, zoom and undo a replacement.
- Import local Quick CSS and see which color variables the native palette supports.
- Run bundled Oneko and the Local clock example in passive native layers. Disabling a plugin removes its layer without requiring a Discord redraw.
- Reduce repeated status writes and add a client performance probe. See [measurements and limits](docs/IMPLEMENTATION_STATUS.md).

## 0.1.4 — 2026-12-11

- Oneko occlusion culling fixed: only windows that really paint in front of Discord cull the cat now; cloaked shells, layered/transparent overlays and the wallpaper no longer empty its region, so the cat is visible again while Discord is focused.

## 0.1.3 — 2026-12-11

- Oneko overlay z-order fixed: the cat stays topmost but is occlusion-culled against every foreign top-level window and clipped to the Discord client bounds, so it renders inside Discord, hides behind other windows and stops chasing the pointer off-window. Mousemove is now dispatched only while the cursor is inside the client viewport, matching BetterDiscord document semantics.

## 0.1.2 — 2026-12-11

- Update manifest and portable package stay on the eight-file distribution contract so installed clients verify every release; the QuickJS-NG licence attribution lives in THIRD_PARTY_NOTICES.md and vendor/.

## 0.1.1 — 2026-12-11

- Oneko now runs the original upstream oneko.js unchanged through the shared JavaScript compatibility adapter: full sprite-state and motion coverage, client-window z-order semantics (the cat hides with Discord and behind covering windows) and BetterPhoenix GUI plugin management.
- Release packaging published the QuickJS-NG licence with the update manifest; 0.1.2 restores the eight-file contract for installed clients.
- Repository documentation reduced to source, user and developer documentation.

## 0.1.0 — 2026-12-10

- Added the precompiled portable Windows ZIP, checksums and download-first setup guide.
- Added standalone first launch with adjacent data, save/restart persistence and extracted-archive verification.

### Native desktop foundation

- Renamed the product, GitHub references, executable names and project folder to BetterPhoenix; retained legacy revision-key read support.
- Added native automatic release checks, verified background staging, independent cancelable update work, a transactional restart helper and tag-driven release packaging.

- Added a standalone Win32 manager with Appearance, Background, Plugins, Client and Updates pages; `npm start` now opens it, and `npm run studio` explicitly runs the development prototype.
- Added full Windows image decode, supported EXIF orientation, bounded resize/PNG normalization, source metadata and failed-replacement retention.
- Aligned opacity ranges with zero support, removed hidden role multipliers, honored PNG alpha and made native wallpaper replacement transactional.
- Added revision/session/heartbeat status with successful visible-frame acknowledgement, replacing historical-observation connection feedback.
- Added shared JSON/native contract fixtures, model/image tests and owned-window control/image smoke checks.
- Kept advanced image UX, wider native visual verification and the custom-plugin runtime open in M0/M1.

### Presentation and setup

- Licensed original BetterPhoenix code, documentation and branding under Apache 2.0, with retained third-party notices.

- Added original phoenix branding and light/dark README banners; removed the browser-prototype showcase from the product presentation.
- Reorganized the README and added setup, compatibility, troubleshooting, contribution and brand guides.
- Added check-backed CI badges, JavaScript/documentation checks on Windows/Linux, and a Windows native build job.
- Replaced the machine-specific native build flow with a dependency-free Node builder that discovers installed MSVC/SDK tools, confines outputs to the project drive and records results. The PowerShell entry delegates to it.
- Added structured issue forms and a pull request template; kept current preview limitations and planned plugins explicit.

### Planning

- Expanded the goal and roadmap to cover native custom plugins and BetterDiscord/Vencord feature families.
- Snapshotted 168 Vencord user plugins, six core plugins and 14 API dependencies; prioritized Oneko, SpotifyCrack and SpotifyControls.
- Documented control-range/rounding/wallpaper gaps and reproduced acceptance of a non-decodable PNG-shaped upload.
- Defined native host/SDK options, milestone dependencies and per-plugin acceptance gates. These documents do not imply the planned runtime or plugins are implemented.
- Set a clean, lightweight native desktop manager as the primary interface goal, with the browser studio kept as development-only tooling.

### Added

- Local theme studio with Ember, Midnight and Moss presets, palette controls, local wallpaper import, opacity and rounding controls.
- Versioned JSON theme validation and portable native theme/config export.
- Bounded Windows client inventory that distinguishes Electron and installation bootstraps from native candidates.
- Source-built standalone Windows launcher and a pinned native D3D11 theme renderer adapted from Phoenix Themes.
- Theme contract, local API, storage/export and inventory tests, plus an optional installed-Chrome smoke check.
- Development milestones and explicit separation of native features from preview-only controls.

### Verification

- Ember palette observed in native Windows Phoenix build `2.0.101321` on the signed-in Friends screen.
- Native wallpaper image loading, mode activation and file reload exercised; full visual coverage remains pending.
- Blur, spacing and text-size controls currently affect the studio preview only.
