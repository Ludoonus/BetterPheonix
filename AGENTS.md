# BetterPhoenix

Personal appearance and future plugin platform for Discord Phoenix. Preserve the user's spelling: **BetterPhoenix**.

- Windows desktop is the first target. Mobile Phoenix access does not establish desktop availability.
- `src/theme.mjs` defines and validates the renderer-independent document. `studio/` is a local authoring preview; it is not Discord itself. Node 22+ is sufficient; no npm packages are needed.
- `vendor/phoenix-themes/` is a modified MIT source dependency, pinned in `SOURCE.json`. Retain its licence and MinHook notices. Our launcher takes an explicit existing executable; keep updater, installer, shortcuts and access-gate modifications out of it.
- Palette, wallpaper, opacity and radius are the initial native renderer contract. Blur, density and text size are preview-only and must stay visibly labelled that way until implemented and verified.
- Require observations on the recorded executable hash before compatibility claims. Ember colors were observed on native Friends in build 2.0.101321; image loading and reload were exercised, but wallpaper visual quality, media preservation and broader screens remain pending. GPU buffer transformations use heuristics. A successful build or dry-run does not establish correct rendering.
- Keep `.local/`, `build/`, `exports/`, downloads, temp files and receipts on this workspace's physical drive. Resolve links before choosing a write location. Never read credentials or account databases for client inventory.
- Use `rtk` for shell commands. The daily Hermes has Serena and Context Mode configured. Begin repository work with Serena initial_instructions, retain its returned session ID, then activate this actual project with that ID and use onboarding as needed; use symbol overviews and references before large file reads. Use Context Mode for long build/test output, broad diagnostics and indexed material, preserving raw evidence in project-owned files. Discover the complete REA catalog when native binary analysis is needed. If an integration actually fails, report its exact error and use a bounded fallback.
- Validate JavaScript with `rtk proxy npm.cmd run check`, `rtk proxy npm.cmd run docs:check` and `rtk proxy npm.cmd test`. Native desktop, renderer and updater build/tests: `rtk proxy npm.cmd run build:desktop`. The Node builder discovers installed tools and is the primary public route; the PowerShell wrapper delegates to it. Use a separate project-local `--out-dir` to validate without replacing an in-use DLL.
- Do not install to AppData, replace the regular Discord shortcut, force an account rollout, or silently terminate an existing Discord session.

See `docs/PLAN.md` for milestones, evidence and unresolved work.

## Delivery priorities

- Product goal: `docs/GOAL.md`. Current execution milestone and acceptance gates: `docs/PLAN.md`. Source inventory: `docs/feature-backlog.json`.
- Product interface: a clean, lightweight native desktop manager. The browser studio is development-only; do not promote its screenshots or package it inside an Electron/webview shell as the product. Current source can remain published as groundwork while the native interface is built.
- P0 repairs: editor/native control ranges and semantics, decoded image validation and usable upload feedback, last-good wallpaper recovery, and real session/revision acknowledgement.
- P1 addons: Oneko first; SpotifyControls and SpotifyCrack next, with source-only native-hook research in parallel. All three remain requested priorities. Implement a narrow real plugin-host slice rather than a browser-only plugin list.
- Existing opacity minima/role multipliers and radius exclusions are documented defects/limits. A decoded wallpaper or written config is not proof of native visual success.
- Treat proposed SDK/capability names as designs until implemented. Do not claim existing BetterDiscord/Vencord DOM/React/webpack code runs unchanged in GPUI.
- Original BetterPhoenix code, documentation and branding use Apache-2.0. Vencord-derived GPL code and Sunbird EUPL code retain their own terms and require an integration/licensing review before reuse; do not relicense upstream code as Apache. Oneko's independent MIT source/art can be adapted with notices.

## Native app and updates

- `native/desktop/` is the product UI/model and native update pipeline. `npm start` opens the built executable; `npm run studio` explicitly starts development tooling.
- Keep update network/hash work separate from appearance input. Check/stage official release assets only, validate fixed-file paths and all hashes, retain staged updates on failure, and preserve user data.
- The update helper is separate from the Discord launcher. Never broaden its fixed replacement list to the workspace or Discord install. The tag-driven release workflow publishes manifests and matching assets; ordinary main pushes do not release binaries.
