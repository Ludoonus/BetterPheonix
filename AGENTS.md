# BetterPheonix

Personal appearance and future plugin platform for Discord Phoenix. Preserve the user's spelling: **BetterPheonix**.

- Windows desktop is the first target. Mobile Phoenix access does not establish desktop availability.
- `src/theme.mjs` defines and validates the renderer-independent document. `studio/` is a local authoring preview; it is not Discord itself. Node 22+ is sufficient; no npm packages are needed.
- `vendor/phoenix-themes/` is a modified MIT source dependency, pinned in `SOURCE.json`. Retain its licence and MinHook notices. Our launcher takes an explicit existing executable; keep updater, installer, shortcuts and access-gate modifications out of it.
- Palette, wallpaper, opacity and radius are the initial native renderer contract. Blur, density and text size are preview-only and must stay visibly labelled that way until implemented and verified.
- Require observations on the recorded executable hash before compatibility claims. Ember colors were observed on native Friends in build 2.0.101321; image loading and reload were exercised, but wallpaper visual quality, media preservation and broader screens remain pending. GPU buffer transformations use heuristics. A successful build or dry-run does not establish correct rendering.
- Keep `.local/`, `build/`, `exports/`, downloads, temp files and receipts on this workspace's physical drive. Resolve links before choosing a write location. Never read credentials or account databases for client inventory.
- Use `rtk` for shell commands. Serena, Context Mode and REA were unavailable during initial setup; prefer them when connected, otherwise use bounded authoritative inspection.
- Validate JavaScript with `rtk proxy node scripts/check.mjs` and `rtk proxy node --test tests/theme.test.mjs tests/integration.test.mjs`. Native build: `rtk proxy powershell.exe -NoProfile -File scripts/build-native.ps1`. Initial compilation also has a retained equivalent command driver in `build/native/build.cmd` because PowerShell startup stalled in that session.
- Do not install to AppData, replace the regular Discord shortcut, force an account rollout, or silently terminate an existing Discord session.

See `docs/PLAN.md` for milestones, evidence and unresolved work.
