# Third-party notices

Original BetterPhoenix code, documentation and branding are licensed under [Apache License 2.0](LICENSE), with attribution in [NOTICE](NOTICE). The package uses `Apache-2.0` metadata and remains marked private to prevent accidental npm publication. Vendored dependencies retain their own licences.

| Component | Source | Licence | Retained notice |
| --- | --- | --- | --- |
| Phoenix Themes, adapted native renderer | [sh-ayu/phoenix-themes](https://github.com/sh-ayu/phoenix-themes/tree/19233b0dfca14658b2b4787169493660af5a655b) | MIT | [LICENSE](vendor/phoenix-themes/LICENSE) |
| MinHook, bundled with the native renderer | [TsudaKageyu/minhook](https://github.com/TsudaKageyu/minhook) | BSD-2-Clause | [LICENSE.txt](vendor/phoenix-themes/third_party/minhook/LICENSE.txt) |
| QuickJS-NG, embedded JavaScript runtime (pinned amalgam v0.18.0) | [quickjs-ng/quickjs](https://github.com/quickjs-ng/quickjs) | MIT | [LICENSE](vendor/quickjs-ng/LICENSE) |
| Oneko JavaScript and sprite | [adryd325/oneko.js](https://github.com/adryd325/oneko.js) | MIT | [Oneko license](plugins/oneko-js/assets/oneko-LICENSE.txt) |

The desktop notice includes the QuickJS-NG and Oneko license texts. Vencord sources in the [SpotifyControls](plugins/spotify-controls-js/upstream) and [SpotifyCrack](plugins/spotify-crack-js/upstream) development fixtures retain the upstream GPL-3.0-or-later headers. The generated fixtures also include MIT-licensed React, React Reconciler and Scheduler with their license text in the bundle headers. The portable app excludes those Vencord plugin sources and their reference bundles. It ships the shared runtime and compiler. The [importer notices](scripts/vencord-tools/NOTICE.txt) list bundled dependencies and their licenses. The Oneko script requested by the original wrapper is cached at its [pinned revision](scripts/vencord-tools/assets.json) under the existing [Oneko license](plugins/oneko-js/assets/oneko-LICENSE.txt).

The native source is pinned to commit `19233b0dfca14658b2b4787169493660af5a655b`. [SOURCE.json](vendor/phoenix-themes/SOURCE.json) records upstream and retained hashes; [BETTERPHOENIX.md](vendor/phoenix-themes/BETTERPHOENIX.md) describes local modifications. Upstream and MinHook notices are also copied alongside locally built native artifacts.
