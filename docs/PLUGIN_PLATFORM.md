# Proposed BetterPhoenix plugin platform

Design as of **2026-12-10, America/New_York**. The interfaces below are proposed, not existing APIs.

The current Windows implementation starts one QuickJS worker per enabled script. This keeps failures local to a plugin, at the cost of one process per addon. Native DLLs still share the manager process. See [Write a local plugin](LOCAL_PLUGINS.md) for the working API and examples.

## Purpose

Support real custom addons for native Phoenix: local installation, managed lifecycle, settings, overlays, semantic UI, application events and provider-backed actions. Oneko and the two Spotify plugins are the first concrete users of those APIs.

Adding a JS interpreter to the existing theme DLL is insufficient. The host must provide useful native capabilities, observable outcomes and resource ownership. Browser globals and Electron webpack modules do not appear automatically in the Rust client.

## Components

| Component | Responsibility |
| --- | --- |
| Controller | Configuration, addon registry, validated settings, operation state and last-good recovery |
| Plugin workers/runtime | Execute addon logic with defined imports, lifecycle and resource limits |
| SDK broker | Enforce capability grants, validate commands, own handles and route events |
| Native bridge | Bind tested window/render/UI/policy integration and report per-build capabilities |
| UI surface service | Own overlays and semantic panel slots; remove them when their plugin/session ends |
| Media providers | Supply real session state and acknowledged commands; expose actual optional capabilities |
| Native desktop manager | Install/enable/disable/reload/remove, show dependency and compatibility errors, edit appearance/settings without a browser or localhost web server |

Proposed implementation direction: Rust controller/broker with a small Windows native adapter and a TypeScript/JavaScript SDK. Compare using an existing runtime adapter with independent hosting before selecting the execution engine. Source-backed host alternatives and licence facts are in [CURRENT_NATIVE_GAPS.md](research/CURRENT_NATIVE_GAPS.md#source-observed-alternatives-proposed-host-choice).

The primary manager is a compact native desktop application. The existing Node/browser studio is development tooling, not the future frontend. Select the native toolkit through a small measured spike; preserve the document/SDK boundary and do not embed the prototype website in an app window.

## Package and manifest

Start with an original local folder; add a portable archive after the lifecycle works. Dependencies use explicit versions, source metadata and recorded hashes. A package contains a manifest, entry module, settings schema, optional assets and licence notices.

Illustrative manifest:

```json
{
  "schemaVersion": 1,
  "id": "betterphoenix.oneko",
  "name": "Oneko",
  "version": "0.1.0",
  "apiVersion": "1",
  "entry": "dist/index.js",
  "capabilities": ["ui.overlay", "input.pointer.window", "assets.read"],
  "assets": ["assets/oneko.png"],
  "settingsSchema": "settings.schema.json",
  "license": "MIT"
}
```

The example describes a future individually licensed Oneko addon; the host project's original code uses Apache-2.0 and the MIT asset/engine notices remain separate. Names/versions are design examples. No custom package is declared compatible with an API that has not shipped.

Validate IDs/paths, schema versions, entry point, dependency graph and required capabilities before loading code. Archive extraction must remain inside the selected package directory. Install/update/remove operate transactionally; a failed update retains the working version.

## Lifecycle and owned resources

States: `discovered`, `installed`, `disabled`, `starting`, `running`, `stopping`, `incompatible`, `failed`. A native surface has its own bridge-session identity; a historical running state cannot survive a dead session.

Proposed callbacks: initialize defaults/migrations, start with a context, receive supported setting/session events, and stop. The host owns all returned resource handles. Every timer, subscription, UI node, asset texture and policy override is associated with a plugin instance and disposed when it stops, crashes or loses its bridge.

Requirements:

- A repeated start cannot create two instances for the same plugin/window.
- Stop is idempotent. A plugin's missing or throwing stop callback does not prevent host cleanup.
- Reload validates the replacement and settings before activating it; failed activation preserves a usable disabled or last-good state.
- Declared restart-required settings show that fact and apply at the appropriate lifecycle boundary.
- Dependencies are loaded/disabled in a defined order; cycles and missing versions produce errors.
- A worker exceeding limits can be stopped. The mechanism must actually isolate execution or support interruption; do not market a plain in-process JS context as a security boundary.

## Capabilities and SDK families

| Proposed capability family | Initial consumer | Meaning / boundary |
| --- | --- | --- |
| `settings`, `storage.plugin` | All addons | Typed defaults, namespaced persistence and migrations |
| `lifecycle`, managed timers | All addons | Owned cleanup, visibility-aware scheduling and restart events |
| `assets.read` | Oneko, themes | Read packaged/selected assets by owned reference, not arbitrary account files |
| `input.pointer.window` | Oneko | Passive coordinates for the selected client window; no global keyboard capture |
| `ui.overlay` | Oneko | Client-bound, DPI-aware, noninteractive sprite/overlay surface |
| `ui.slot.accountPanel` | SpotifyControls | Mount owned UI above the native account row when that semantic slot is verified |
| `ui.components`, `ui.dialogs` | Settings and later addons | Host-rendered primitives with accessibility and ownership |
| `events.window`, `events.session` | All UI addons | Session identity, resize, visibility, close and capability changes |
| `media.spotify.read` | SpotifyControls | Track/art/progress/provider metadata for a selected real session |
| `media.spotify.control` | SpotifyControls | Only the playback operations supported by the selected provider |
| `spotify.policy.voicePause` | SpotifyCrack | Build-validated override of Discord's auto-pause policy |
| `spotify.policy.idleActivity` | SpotifyCrack | Build-validated idle-activity decision override |
| `spotify.policy.listenAlong` | SpotifyCrack | Separately validated local eligibility integration; not a service entitlement |
| Commands, context menus, notifications | M5+ addons | Scoped registrations and cleanup using native contexts |
| Message/composer, profiles, navigation | M5/M6 addons | Explicit semantic access backed by tested application adapters |
| Network provider broker | Optional integrations | Declared destinations/scopes and structured errors, without exposing host secrets |

These are proposed public identifiers. A runtime handshake resolves each to available, unavailable or limited behavior with a reason. A plugin can require a capability or degrade an optional action; it must not pretend an unsupported command succeeded.

Custom native extensions are a separate privileged class with explicit ABI/build constraints. Ordinary script addons use the broker. Reference `BdApi.Patcher`/webpack-string replacement cannot be offered as an unrestricted native patch promise.

## Native UI contract

Start with owned overlays and a small set of native components: row/column, text, image, button, progress/seek and menu primitives. Add reusable settings fields, dialogs, lists and tooltips as shared features mature.

Each mount identifies the owner plugin, native window, verified semantic slot and stable node key. The host tracks focus, input, scaling, layout and disposal. It rejects unavailable slots and reports the reason. A separately hosted browser player is not counted as an in-client SpotifyControls panel.

Marshal UI mutations onto the correct native UI/render scheduling boundary. Use owned handles and copied data across the bridge, not retained pointers into a transient GPUI element tree. Apply per-frame style rules where the toolkit rebuilds elements; use bounded command queues so addon work cannot block input or draw callbacks. A worker boundary contains script failures, while native locator/ABI correctness still requires independent build checks.

Oneko can use a native overlay route before generic layout insertion exists, provided it stays bound to Phoenix, never intercepts Discord input, hides correctly and is removed on unload. The wallpaper/background pass does not already satisfy that overlay API.

## Media provider contract

Define a provider-neutral player model: provider/session identity, active device when known, track metadata and links when available, cover asset, position/duration, play state, shuffle/repeat/volume when supported, and an operation capability set.

1. **Local Windows Spotify session:** probe OS access and packaging requirements, then select Spotify by real session identity. Read metadata/art and use advertised transport controls. GSMTC does not provide a volume operation; never silently change system-wide audio as a substitute for Spotify volume.
2. **Process audio provider, if chosen:** identify the intended Spotify process/session, control only its audio level and explain that scope.
3. **Spotify Connect provider, if chosen:** implement the currently supported official authorization flow and scopes with an authenticated host broker. Service/account/device requirements remain visible. OS playback support is not proof that an online Connect operation is permitted.

Every command returns an acknowledged outcome, unsupported result or actionable error; reconciled state follows. Include missing player/device, session switch, expired authorization, disconnect, rate/error responses and deliberate user pauses.

SpotifyCrack's policy hooks are independent of these transport controls. Keep actual subscription/service errors separate from a local eligibility decision. Do not simulate auto-pause suppression by repeatedly forcing playback.

## Theme/control contract shared with addons

Publish a single supported-control descriptor: ID, type, range, default, units, scope, dependencies, preview support and native capability. Use it for validation, preview forms, export and native parsing fixtures.

Desired state and observed state are separate. Every apply carries a revision, canonical document hash, asset hash and expected bridge session. Status distinguishes parsed config, prepared resources and first successful native presentation. A receipt includes effective values and rejected/limited fields. A missing heartbeat expires the live connection.

Decode/normalize images and prepare assets off the input/render path. Swap resources only at a safe frame boundary and retain the last-good resource on failure. Publish status asynchronously on state transitions and a bounded heartbeat, rather than doing synchronous filesystem work on every draw.

Native apply acknowledgement proves a host operation reached its stated stage. Native screenshots/behavior tests still establish whether a control looks and behaves correctly.

## Compatibility and porting

- First-class support is for original BetterPhoenix SDK packages.
- Port exact reference behaviors/settings with source pinning and licence notices.
- Add narrowly scoped compatibility helpers after native equivalents exist: storage/settings, logging, selected UI helpers, commands/menus, utilities and events.
- Existing React/DOM nodes, browser stylesheets, Flux/webpack modules and Vencord source patches require translation. Installation diagnostics list those dependencies rather than claiming drop-in support.
- Keep addon licence obligations separate from root-project licensing. Before copying GPL/EUPL framework or plugin code, record the appropriate project/distribution decision; do not silently relicense it as Apache-2.0. Oneko's independently available MIT engine/art offers a straightforward licensed port route.

## Developer and recovery experience

Provide an SDK reference, starter addon, native hello-world example, Oneko/media samples, schema validation, capability inspector and plugin-scoped structured logs. Logs describe addon state/errors by default and do not dump message contents or credentials.

Safe mode starts the ordinary client with addons disabled. A user can disable one addon, inspect its error, restore settings or roll back a package. Hook compatibility problems do not require editing the installed Discord executable or overriding account access.

## First custom-addon acceptance test

An original plugin built in a separate local folder can be installed without modifying BetterPhoenix application source, request a documented capability, mount a native element, persist a typed setting, react to a supported event, survive restart once, and fully clean up on disable/remove. The same test covers failed initialization, a thrown handler, an unavailable capability and a lost native session.

This is the gate for calling BetterPhoenix a custom-plugin platform. A list of plugin names or toggles in the studio is insufficient.
