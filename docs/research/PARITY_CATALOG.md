# BetterDiscord and Vencord capability catalogue

As of **2026-12-10, America/New_York**. This is a planning snapshot, not a claim that the listed features work in BetterPheonix.

## Scope and evidence

Functional parity means reproducing an extension's useful behavior through a documented Phoenix adapter and verifying it in the native client. It does not mean that Electron JavaScript, React components, webpack patches or arbitrary browser CSS run unchanged inside GPUI.

The source snapshots are:

| Project | Pinned revision | Inspected surface |
| --- | --- | --- |
| Vencord | [`d2ca11f59747f1c4fb7c10a3fee62c2ef40186f2`](https://github.com/Vendicated/Vencord/tree/d2ca11f59747f1c4fb7c10a3fee62c2ef40186f2) | Plugin entry metadata, plugin types, plugin manager, theme/settings APIs and API directories |
| BetterDiscord | [`8ee45aefd439a83264c0c1884bf4c55a88ee0375`](https://github.com/BetterDiscord/BetterDiscord/tree/8ee45aefd439a83264c0c1884bf4c55a88ee0375) | Public API directory, addon manager API, README and licence; official user/developer documentation |

The [machine-readable backlog](../feature-backlog.json) contains **168 top-level Vencord plugins**, **6 core plugins** and **14 internal API dependency modules**, kept separate. The 168 plus 6 feature definitions reconcile with the [public catalogue's advertised 174 plugins](https://vencord.dev/plugins/). Availability still varies by target: some entries explicitly target web, Discord desktop, Vesktop or development builds.

The [BetterDiscord plugin catalogue](https://betterdiscord.app/plugins) and [theme catalogue](https://betterdiscord.app/themes) are community collections, not fixed built-in inventories. Custom addons can implement new behavior outside either site's current lists. Consequently, “everything they support” needs both an extensible API and a continuously assessed catalogue; it cannot be reduced to a finite promise that every third-party addon will run.

The retained research receipts under `.local/research/parity-catalog/` record exact source paths, hashes and sizes. They are local evidence, not shipping dependencies.

## What the upstream platforms actually provide

BetterDiscord's baseline is JavaScript addons, CSS themes, a live CSS editor, transparent-window support and separate modded/unmodded launch paths. Its public `BdApi` exposes commands, component/UI helpers, context menus, scoped data, DOM operations, React hooks, logging, networking, function patching, addon management, React utilities and webpack discovery. The explicit DOM/React/webpack APIs explain why a native host needs a new compatibility layer. [User guide](https://docs.betterdiscord.app/users/), [API overview](https://docs.betterdiscord.app/api/), [pinned API source](https://github.com/BetterDiscord/BetterDiscord/tree/8ee45aefd439a83264c0c1884bf4c55a88ee0375/src/betterdiscord/api).

BetterDiscord addons carry metadata, expose lifecycle hooks and can supply settings. The addon manager responds to plugin/theme files and provides enable, disable and reload operations. Browser CSS themes can express selectors, layout, images, fonts and remote imports far beyond a fixed palette. [Plugin structure](https://docs.betterdiscord.app/plugins/introduction/structure), [addon API source](https://github.com/BetterDiscord/BetterDiscord/blob/8ee45aefd439a83264c0c1884bf4c55a88ee0375/src/betterdiscord/api/addonapi.ts), [theme guide](https://docs.betterdiscord.app/themes/), [remote imports](https://docs.betterdiscord.app/themes/tutorials/remote).

Vencord bundles its standard plugins, exposes QuickCSS and themes, and offers optional settings synchronization. Its plugin definitions include lifecycle, dependencies, restart requirements, settings, commands, Flux event handlers and UI extension points. Its manager registers and removes the relevant hooks as plugins start and stop. [Pinned README](https://github.com/Vendicated/Vencord/blob/d2ca11f59747f1c4fb7c10a3fee62c2ef40186f2/README.md), [plugin definition](https://github.com/Vendicated/Vencord/blob/d2ca11f59747f1c4fb7c10a3fee62c2ef40186f2/src/utils/types.ts), [manager](https://github.com/Vendicated/Vencord/blob/d2ca11f59747f1c4fb7c10a3fee62c2ef40186f2/src/api/PluginManager.ts).

Vencord's extension surfaces include message events, message accessory/decorations, message action buttons, chat buttons, member decorators, notices, notifications, profile badges, server list hooks, context menus, commands, storage and settings. Custom Vencord plugins live under `src/userplugins` and currently require a source rebuild; that is different from BetterDiscord's single-file addon workflow. BetterPheonix should support local third-party packages directly rather than requiring users to rebuild the host for every plugin. [API source](https://github.com/Vendicated/Vencord/blob/d2ca11f59747f1c4fb7c10a3fee62c2ef40186f2/src/api/index.ts), [developer overview](https://docs.vencord.dev/plugins/common/), [custom plugins](https://docs.vencord.dev/installing/custom-plugins/).

## Feature families and native delivery gates

These are proposed BetterPheonix work packages inferred from the upstream surfaces. `P0` repairs the appearance baseline; `P1` provides the requested plugin path; `P2` expands coverage. Every native item needs its own capability check and acceptance evidence.

| Stable backlog ID | Coverage to aim for | Phoenix dependency and acceptance gate |
| --- | --- | --- |
| `appearance.theme-engine` | Theme packages, presets, variables, local overrides, hot reload, custom typography/layout and declared selector support | Native semantic styling is needed beyond GPU recoloring. Apply a theme across chat, sidebars, settings, menus and popouts; report unsupported rules instead of accepting them silently. |
| `appearance.wallpaper-workflow` | File/drop/paste import, thumbnail, image details, replace/remove, cover/contain, focal position, opacity and portable assets | Decode and validate real images; preserve orientation and resolution deliberately; acknowledge native application. Test several aspect ratios, failed files, restart persistence and export/import with the actual image included. |
| `runtime.bridge-and-ack` | Build detection, current capabilities, apply/reject results and readback | A write to CSS/config is not proof of rendering. Native process must acknowledge a theme revision and actual capabilities; disconnected/unsupported state must remain visible. |
| `plugins.lifecycle` | Discover, load, enable, disable, reload, dependencies, version compatibility and cleanup | A real runtime and typed host bridge are required. A custom package starts inside the native session, and disabling it removes timers, listeners, UI and patches; failure of one plugin leaves the host usable. |
| `plugins.manager` | Searchable plugin list, per-plugin settings, metadata/source, local package installation and diagnostics | Manage native host state rather than browser mock cards. Verify install/update/remove and restart persistence for a third-party example. |
| `plugins.settings-and-storage` | Scoped settings, typed inputs, defaults, validation, migrations and import/export | Transactional per-plugin storage and subscriptions. Validate migrations and ensure one plugin cannot overwrite another's settings. |
| `ui.components-and-slots` | Settings pages, buttons, panels, modals, toasts, tooltips, overlays and persistent player slots | Native layout/input integration, not a detached authoring-page widget. Verify focus, clipping, scroll, resize, DPI and teardown in Discord. |
| `runtime.events-and-state` | Typed account/channel/guild/message/voice/presence/media events and state snapshots | Map supported Phoenix state/dispatch points for each build. Test subscription ordering, logout/account switch and removal of listeners on stop. |
| `ui.commands-menus-actions` | Slash commands, keybinds, context menus, chat buttons, message actions/accessories and decorators | Semantic command/composer/menu hooks. Verify invocation, correct target context, conflicts and disposal. |
| `media.spotify` | Now playing, artwork, playback controls, progress/seek, repeat/shuffle/volume where supported, activity and share actions | A service/OS adapter plus native UI slot; expose capabilities and errors truthfully. Test Spotify running/stopped/disconnected and unsupported commands. See the priority plugin specification for the exact two Spotify plugin behaviors. |
| `voice.audio-notifications` | Call timers, notification volume, voice/session indicators, narrator, device and stream controls | Voice and audio capabilities need real state/control integration. Test that a local preference changes the intended sound or indicator without altering unrelated audio. |
| `chat.composer-and-messages` | Reply defaults, timestamps, text transforms, character counts, attachment utilities, search/context enhancements and message presentation | Composer and message model access with explicit action hooks. Test sending/editing/replying with ordinary client behavior intact; server-authoritative restrictions remain server-authoritative. |
| `organisation.guilds-channels-dms` | Server folders, pinned/reordered DMs, channel defaults, unread tools, member counts and navigation | Model and layout hooks. Verify ordering/persistence and navigation across multiple servers without losing the current channel. |
| `profiles.presence-and-identity` | Local user display customizations, role colors, badges/decorations, profile utilities and custom rich presence | Profile presentation slots, presence state and appropriate action APIs. Mark local-only changes; verify they do not claim remote account state changed. |
| `accessibility.performance` | Reduced motion, text/spacing improvements, keyboard navigation, idle behavior and animation options | Native accessibility/layout/input hooks and measurable runtime cost. Test keyboard-only use, DPI changes and reduced-motion settings. |
| `privacy.client-controls` | URL cleanup, client telemetry preferences, activity/typing presentation choices and local filters | Target the actual native subsystems and state the coverage. Verify each named event path; a preference toggle alone does not prove suppression. |
| `developer.sdk-and-diagnostics` | Plugin templates, API docs, structured logs, inspector, capability probes, build compatibility tests and reload tooling | Stable host API and observable native status. Build and load an independently authored example plugin; report failing hooks and API versions precisely. |
| `distribution.updates-recovery-sync` | Modded/unmodded launch, upgrades/rollback, backups, recovery mode and optional settings sync | Versioned packages and reversible lifecycle. Test a broken plugin/theme update and recovery without losing settings; keep sync optional and scope its data explicitly. |
| `compatibility.porting` | Per-plugin mapping, platform support and limited compatibility adapters | Assess each addon as native port, adapter candidate, unsupported or not applicable. Browser-only features such as PWA behavior or React error decoding need a meaningful native replacement or an explicit not-applicable classification. |
| `fun.oneko` | Pointer-following animated companion and its settings | Native pointer coordinates, composited sprites and lifecycle. Verify motion inside the actual client, DPI/resize behavior, clipping, idle/minimized behavior and complete removal on disable. |

## Plugin inventory usage

`docs/feature-backlog.json` is the authoritative frozen inventory for this snapshot. Every top-level plugin has its exact display name, source path and a bounded upstream description excerpt, so the catalogue records what the plugin claims to do as well as its name. These descriptions are attributed metadata, not evidence that the behavior works in Phoenix.

Three requested plugins are now `source-assessed`: their behavior and proposed requirements have been reviewed in the priority specifications. Their `implementationStatus` is still `not-implemented` and their `nativeFeasibility` remains `unverified`. The other **165 top-level plugins** remain `unassessed`. An empty `requiredCapabilities` array means **not assessed yet**, not “no dependencies.” Required capability identifiers on the assessed entries are proposed SDK names from [PLUGIN_PLATFORM.md](../PLUGIN_PLATFORM.md), not existing native APIs.

Each entry also records path-based build gating and conditional build flags actually referenced in its entry source. The [pinned upstream build logic](https://github.com/Vendicated/Vencord/blob/d2ca11f59747f1c4fb7c10a3fee62c2ef40186f2/scripts/build/common.mjs) treats `.web` as web **or Vesktop**, `.browser` as web-only, `.desktop` as Discord desktop or Vesktop, and `.discordDesktop`/`.vesktop` as exclusive targets. `.dev` requires a development build. These are upstream path gates; they do not establish native Phoenix applicability or full runtime support.

The three requested plugins have `requested: true`, priority `P1` and a proposed execution order:

1. **oneko** — first proof that a custom plugin can render and respond to pointer events in native Phoenix.
2. **SpotifyControls** — native player surface and real media adapter, with unsupported operations visibly disabled.
3. **SpotifyCrack** — source-defined activity/voice/listen-along behavior after the relevant Phoenix state/control hooks are identified.

They share the same priority tier; execution order follows the prerequisites. The separate [priority plugin specification](PRIORITY_PLUGINS.md) contains their actual upstream behavior and acceptance cases. The overall milestone order belongs to [PLAN.md](../PLAN.md).

Core plugin entries are recorded separately because their packaging differs. Internal API modules are infrastructure work, not extra end-user plugin promises. Re-run the inventory against a new pinned revision when upstream changes, then assess additions and removals explicitly.

## Licensing and compatibility boundaries

BetterDiscord's pinned project licence is [Apache-2.0](https://github.com/BetterDiscord/BetterDiscord/blob/8ee45aefd439a83264c0c1884bf4c55a88ee0375/LICENSE). Vencord's [licence file](https://github.com/Vendicated/Vencord/blob/d2ca11f59747f1c4fb7c10a3fee62c2ef40186f2/LICENSE) and [source headers](https://github.com/Vendicated/Vencord/blob/d2ca11f59747f1c4fb7c10a3fee62c2ef40186f2/src/utils/types.ts) identify GPL version 3 or later for the inspected code. Individual third-party plugins and assets can have separate terms.

Before copying or adapting upstream implementation or assets into distributed BetterPheonix packages, record the applicable licence, attribution and distribution decision. The current root `UNLICENSED` notice should not be treated as permission to relicense copied GPL code. This catalogue records behavior, source names and planning requirements; it does not import upstream implementation into the running app.

The product target is broad functional coverage with an open custom-plugin surface. Unchanged loading of arbitrary BetterDiscord/Vencord plugins, arbitrary CSS selector support and blanket compatibility across every Phoenix update are **unproven** and must remain separate from that goal.
