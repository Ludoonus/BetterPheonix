# Contributing to BetterPhoenix

Start with the [product goal](docs/GOAL.md), [delivery plan](docs/PLAN.md) and [current support](docs/COMPATIBILITY.md). The active milestone repairs control semantics, images and native feedback; the requested plugin priorities are Oneko, SpotifyControls and SpotifyCrack.

Original BetterPhoenix code is licensed under [Apache 2.0](LICENSE). Review [NOTICE](NOTICE) and the [third-party notices](THIRD_PARTY_NOTICES.md) before proposing code reuse. Keep upstream notices and the pinned renderer provenance intact.

## Local setup

Follow [Getting started](docs/GETTING_STARTED.md). Source builds and JavaScript checks need Node.js 22+; native work needs the installed Windows C++ toolchain and SDK. The built manager runs without Node.js. No npm dependencies are required.

```sh
npm run check
npm run docs:check
npm test
```

For native source or build changes:

```sh
npm run build:desktop
```

Use a separate `--out-dir` when the default DLL is in use. Do not silently stop a running Discord session or modify an installed client to make a check pass.

## Useful boundaries

- `native/desktop/`: native manager, Windows model/image handling and owned-window smoke tests.
- `src/native-status.mjs`: development-tool consumer of live renderer stages.
- `src/theme.mjs`: document validation, preset values and native token compilation.
- `src/storage.mjs`, `src/server.mjs`: project-local state, export and studio API.
- `studio/`: authoring UI and sample conversation.
- `scripts/`: build/check tooling.
- `vendor/phoenix-themes/`: pinned renderer and native launcher; preserve licences and source hashes when making documented changes.
- `docs/`: setup, compatibility, source-backed research, milestones and the reference inventory.

Keep work scoped to a concrete user outcome. Reference a roadmap task and describe the acceptance check. A shared API should be driven by a real addon rather than a long list of unimplemented names.

## Verification claims

Separate source assessment, implementation, host application and native observation. A browser screenshot does not prove a native plugin works. A config save, successful compile, dry-run or image-decode log each establishes a narrower result.

For a native behavior claim, record the client build/hash, bridge/plugin version and the actual result. Check failure/restart/cleanup behavior where relevant. Keep private screenshots and logs under `.local/`; publish only sample data and concise findings.

## Optional browser check

```sh
npm run smoke
```

This uses an existing Chrome installation and a disposable project-local profile. Set `BETTERPHOENIX_CHROME` to its executable when installed elsewhere. It exercises presets, image selection, save/export and desktop/small-screen layouts, then removes its profile. This is studio verification, not native-client coverage.

## Pull requests and bug reports

Describe the problem, resulting behavior and validation. Preserve the spelling **BetterPhoenix**, keep documentation links working, and label planned or preview-only features accurately. The repository templates request the relevant details.

Do not commit `.local/`, `build/`, `exports/`, account information, credentials, personal photos or live Discord screenshots. Do not promote the browser prototype as the product interface; the target is a lightweight native desktop manager. Add genuine desktop screenshots only when that interface exists, using nonpersonal sample data.
