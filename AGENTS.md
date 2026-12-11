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

## Required plugin-porting rule — user instruction, 2026-12-11

- Convert the actual original plugins. A newly written lookalike with the same name or broad feature description is not an acceptable substitute.
- Start from pinned upstream source and original assets. Preserve its algorithms/state transitions, timings, settings/defaults, interactions, appearance, lifecycle and cleanup. Retain provenance, hashes and all upstream licences/attribution.
- Add the minimum native host adapters/compatibility APIs or traceable source-to-native translation needed for Phoenix. Map each adaptation to the original source; do not redesign plugin behavior, redraw substitute assets, invent settings or silently omit features.
- If a host/API mismatch prevents a faithful port, implement the shared adapter or report the exact unfinished gap. Ask before replacing the original behavior with an alternative. A partial port remains explicitly partial.
- Each plugin needs upstream metadata, bundled required assets, an adaptation/parity record, and meaningful regression checks against the pinned original behavior. Compilation or a DLL loading alone cannot establish parity.
- Oneko must use the retained original Oneko engine behavior and sprite from `.local/research/priority-plugins/`, including eight directions and idle/alert/scratch/tired/sleep states. The current hand-drawn orange-cat implementation is a prototype replacement to be superseded, not a completed Oneko port. The Vencord wrapper has no size/speed settings; do not present invented controls as original settings.

## Compatibility adapter architecture — user clarification, 2026-12-11

- The goal is essentially plug-and-play reuse of existing BetterDiscord/Vencord CSS themes and JS/TS plugins through a shared compatibility adapter for the new native Discord/Phoenix engine. Preserve the native Rust client, renderer and efficiency.
- Keep original theme/plugin source and assets unchanged wherever possible. Resolve/package dependencies and perform only required install-time transformation (for example TypeScript compilation), with original provenance intact. A catalog of manually rewritten C++ plugins is not the target architecture.
- Build shared compatibility APIs and native bindings for the old plugin/theme contracts. Run required JS in a lightweight controlled runtime or similarly efficient adapter. Do not replace Phoenix with Electron, Chromium, a WebView, an emulated whole Discord web client, or a second heavyweight permanent frontend.
- Map CSS rules/selectors/variables to supported native styling and expose real compatibility coverage. Palette extraction alone is not theme compatibility. Implement missing shared adapters rather than redesigning each plugin from its description.
- Demonstrate a vertical slice using the original Oneko JS and original sprite through that adapter. Any current hand-transcribed native engine may be a parity/reference fixture, but must not be advertised as proof of loading original JS plugins.
- Track BdApi/Vencord API and dependency coverage; unsupported native/client/server APIs remain explicit gaps, never fake successful plug-and-play support. Preserve plugin defaults, behavior, cleanup and licences.
- Measure incremental startup cost, idle CPU/RAM, frame/input/render overhead and multi-plugin behavior against the unmodified native client. Keep the main native render path responsive; no busy polling or heavyweight processing on its UI thread.
- This clarification supersedes prior wording that allowed per-plugin source-to-native translations as the main delivery strategy. Preserve useful completed work and tests without treating it as completed compatibility support.
