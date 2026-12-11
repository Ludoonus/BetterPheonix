# Changelog

## Unreleased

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
