# Third-party notices

Original BetterPhoenix code, documentation and branding are licensed under [Apache License 2.0](LICENSE), with attribution in [NOTICE](NOTICE). The package uses `Apache-2.0` metadata and remains marked private to prevent accidental npm publication. Vendored dependencies retain their own licences.

| Component | Source | Licence | Retained notice |
| --- | --- | --- | --- |
| Phoenix Themes, adapted native renderer | [sh-ayu/phoenix-themes](https://github.com/sh-ayu/phoenix-themes/tree/19233b0dfca14658b2b4787169493660af5a655b) | MIT | [LICENSE](vendor/phoenix-themes/LICENSE) |
| MinHook, bundled with the native renderer | [TsudaKageyu/minhook](https://github.com/TsudaKageyu/minhook) | BSD-2-Clause | [LICENSE.txt](vendor/phoenix-themes/third_party/minhook/LICENSE.txt) |
| QuickJS-NG, embedded JavaScript runtime (pinned amalgam v0.18.0) | [quickjs-ng/quickjs](https://github.com/quickjs-ng/quickjs) | MIT | [LICENSE](vendor/quickjs-ng/LICENSE) |

The native source is pinned to commit `19233b0dfca14658b2b4787169493660af5a655b`. [SOURCE.json](vendor/phoenix-themes/SOURCE.json) records upstream and retained hashes; [BETTERPHOENIX.md](vendor/phoenix-themes/BETTERPHOENIX.md) describes local modifications. Upstream and MinHook notices are also copied alongside locally built native artifacts.
