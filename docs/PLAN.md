# BetterPhoenix delivery plan

As of **2026-12-10, America/New_York**. This replaces the initial appearance-only plan.

**Product goal:** a clean, lightweight native Windows desktop app and Phoenix custom-plugin platform with the useful coverage of BetterDiscord and Vencord. The manager must not be a web app or embedded-webview wrapper. The first plugin priorities are **Oneko, SpotifyCrack and SpotifyControls**. [GOAL.md](GOAL.md) defines completion; this document owns execution status.

**Current milestone: M0 — a native desktop manager with trustworthy controls and images.** The browser studio remains internal development tooling and is not the product interface or promotional showcase. The native manager and first control/image/status fixes are implemented from source. M0 remains open for the full visual and image UX acceptance matrix; the plugin runtime is still planned.

## 1. What the first build actually delivers

| Area | Current evidence | Status |
| --- | --- | --- |
| Native manager | Four Win32 pages; real-window smoke checks save, navigation and image callbacks | Implemented; broader keyboard/DPI checks pending |
| Native palette | Ember observed in signed-in Friends on Phoenix `2.0.101321` | Narrow native verification |
| Desktop images | Full WIC decode, EXIF orientation, 20 MiB/32 MP input bounds, 4096-edge PNG normalization, source metadata | Model and UI regression checks pass |
| Wallpaper renderer | Transactional replacement, alpha handling and image-only watch implemented | Full native visual matrix pending |
| Opacity | Desktop/JS/native accept 0–1; uniform panel alpha cap replaces hidden role multipliers | Shared/model contract tested; native visual coverage pending |
| Rounding | Scales eligible existing corners and reports that scope | Partial heuristic |
| Blur, density and preview text size | Retained in documents; omitted from desktop controls/native output | Development preview only |
| Save/apply feedback | Revision/session/heartbeat stages; exact visible-frame acknowledgement required | Implemented; end-to-end live probe pending |
| Legacy studio upload | Signature-only development endpoint remains | Known development-tool limitation |
| Custom plugins | No lifecycle host, SDK implementation or installer | Not implemented |
| Oneko / SpotifyCrack / SpotifyControls | Researched against pinned upstream source | Not implemented |

Detailed findings: [editor/photo audit](research/CURRENT_EDITOR_GAPS.md), [native audit](research/CURRENT_NATIVE_GAPS.md). Build success, a changing browser preview and a decoder log are separate kinds of evidence; none replaces native visual verification.

## 2. Reference scope and parity contract

Research snapshots:

- **Vencord:** [`d2ca11f59747f1c4fb7c10a3fee62c2ef40186f2`](https://github.com/Vendicated/Vencord/tree/d2ca11f59747f1c4fb7c10a3fee62c2ef40186f2), dated 2026-12-08.
- **BetterDiscord:** [`8ee45aefd439a83264c0c1884bf4c55a88ee0375`](https://github.com/BetterDiscord/BetterDiscord/tree/8ee45aefd439a83264c0c1884bf4c55a88ee0375), dated 2026-12-06, plus its official user/developer/API documentation.
- Inventory: **168 top-level Vencord plugins, 6 core plugins and 14 internal API modules**. The 168+6 user/core entries account for the advertised 174 total. The 14 API modules are infrastructure.

[feature-backlog.json](feature-backlog.json) retains every inventory entry and its pinned source URL. [PARITY_CATALOG.md](research/PARITY_CATALOG.md) maps the platform features. Items marked `unassessed` are unfinished investigation, not compatible plugins. An empty capability list means unknown requirements, not zero permissions.

BetterDiscord's community marketplace and arbitrary custom code are open-ended. Maintain a versioned inventory, assessment process and SDK rather than claiming that all future addons will work unchanged.

Compatibility levels:

1. **Native BetterPhoenix addons:** first-class plugins using the versioned host API.
2. **Behavior ports:** independently implemented or correctly licensed adaptations of specific reference plugins.
3. **Theme import subsets:** supported variables/selectors translated with an explicit unsupported-feature report.
4. **Compatibility shims:** selected BetterDiscord/Vencord helper APIs mapped to native capabilities after those capabilities exist.
5. **Unsupported/unassessed:** DOM, React, webpack source patches and server/service-dependent behavior remain explicitly classified until ported or resolved.

Importing an addon file never by itself establishes compatibility. Changing a client-side eligibility check does not establish a successful server-controlled operation.

## 3. Feature families and delivery coverage

| Family ID | Reference capability to cover | Delivery path |
| --- | --- | --- |
| `appearance.theme-engine` | Themes, custom CSS, palette, typography, layout, effects, hot reload | M0 contract; M5 semantic styling and import diagnostics |
| `appearance.wallpaper-workflow` | Backgrounds, transparency, assets, practical image handling | M0 complete first; M5 advanced effects/bundles |
| `runtime.bridge-and-ack` | Actual running-client integration and build compatibility | M0 status acknowledgement; M1 versioned bridge |
| `plugins.lifecycle` | Start/stop, enable/disable, reload, recovery, dependency disposal | M1 |
| `plugins.manager` | Browse local addons, inspect, install, enable, update, remove | M1 basic local flow; M5/M7 richer management |
| `plugins.settings-and-storage` | Defaults, forms, persistent settings, migrations and addon state | M1; expand in M5 |
| `ui.components-and-slots` | Panels, overlays, buttons, images, lists, dialogs and reusable UI | M1 overlay; M3 native account-panel slot; M5 wider components |
| `runtime.events-and-state` | Dispatch subscriptions, reactive stores and application state | M1 lifecycle/window events; M4 policy state; M5 wider application adapters |
| `ui.commands-menus-actions` | Commands, context menus, tooltips, notifications and actions | M3 Spotify menus; M5 shared APIs |
| `media.spotify` | Metadata, player controls, progress, devices, activity and Listen Along behavior | M3 and M4 |
| `voice.audio-notifications` | Voice/audio policy, indicators, sound and notification utilities | M4 narrow Spotify hook; M6 plugin waves |
| `chat.composer-and-messages` | Composer helpers, message UI, formatting and event-driven utilities | M5 shared APIs; M6 ports |
| `organisation.guilds-channels-dms` | Navigation, folders, search and server/channel/DM customization | M5 semantic access; M6 ports |
| `profiles.presence-and-identity` | Profile/activity display and identity-related UI | M4 Spotify activity; M6 ports |
| `accessibility.performance` | Motion preferences, focus, keyboard use, readability and measurable overhead | Required at every milestone; M6 advanced addons |
| `privacy.client-controls` | Local privacy controls and transparent diagnostics/data handling | M1 capability model; M6 individual ports |
| `developer.sdk-and-diagnostics` | Types, examples, logs, errors, capability inspector, tooling | M1 SDK; M5 developer tools |
| `distribution.updates-recovery-sync` | Versioning, addon updates, backup/restore, safe mode and packaging | M1 recovery; M7 distribution/sync |
| `compatibility.porting` | Third-party helper mappings, migration/import diagnostics and port documentation | M5/M6 |
| `fun.oneko` | Pointer-following native cat with proper lifecycle and artwork | M2, first visible native plugin |

The backlog includes the complete reference list. Per-plugin parity requires its own feature/settings/edge-case assessment; a family being available does not automatically complete its dependent plugins.

## 4. Proposed architecture

```mermaid
flowchart TD
  Desktop[Native desktop manager] --> Controller[BetterPhoenix controller]
  Controller --> Desired[Validated theme and addon settings]
  Desired --> Bridge[Versioned native bridge]
  Bridge --> Phoenix[Native Phoenix UI and approved policy hooks]
  Bridge --> Status[Session capabilities and revision receipts]
  Status --> Controller
  Controller --> Host[Plugin host with owned lifecycle]
  Host --> SDK[Versioned BetterPhoenix SDK]
  SDK --> UI[Native surfaces and semantic UI slots]
  SDK --> Media[Media provider broker]
  SDK --> Events[Scoped events, settings and storage]
  UI --> Bridge
  Events --> Bridge
  Media --> Local[Windows media sessions]
  Media --> Connect[Optional Spotify Connect provider]
```

### Roles

- Build the native desktop manager as the primary appearance/plugin/client interface. Keep the Node studio only as temporary internal development tooling; retire its user-facing role. Do not package a browser or localhost web server as the desktop product.
- Evolve the current small native renderer into a bridge with a versioned command/status contract. Use structured operations and capability identifiers, not arbitrary scripts inside the draw hook.
- Proposed controller/bridge direction: a Rust native app/host for interface, lifecycle, state and provider coordination, with the smallest necessary Windows/C++ rendering or locator adapter. Choose a real native toolkit after a small startup/memory/package-size spike. Reuse the theme document and bridge contract rather than wrapping the old website.
- Run user scripts in a controlled worker/runtime with a brokered SDK. A plain Node `vm` or a JavaScript object named `sandbox` does not establish isolation. Preserve the ability to stop a bad worker without leaving native resources behind.
- Keep ordinary plugins away from raw process-memory patching and account credentials. A separately reviewed native adapter owns each build-specific locator and publishes whether it is available.

### Native integration decision gate

Evaluate two routes in M1:

| Route | Evidence/benefit | Decision requirement |
| --- | --- | --- |
| Independent BetterPhoenix host and bridge | Reuses our project-local launch path; controls the SDK and release lifecycle | Prove actual overlay rendering, event cleanup and one semantic UI slot on the target Windows build |
| Optional adapter to an existing native runtime such as Sunbird | Pinned Sunbird source demonstrates native user-panel UI resources and separately gated Spotify voice/idle hooks | Verify exact Windows build support, API version, source/licensing implications, project-local launch and removal of unrelated account-access behavior |

Sunbird is evidence and a possible adapter, not a required installed dependency. Its macOS-only/unreleased element-rule prototype is not a Windows feature commitment. Keep the public BetterPhoenix SDK independent of whichever low-level bridge passes the gate.

See [PLUGIN_PLATFORM.md](PLUGIN_PLATFORM.md) for the proposed lifecycle, package format, capabilities and porting rules.

## 5. Milestones and acceptance gates

### M0 — native desktop manager, controls, images and feedback · P0 · in progress

**Baseline problem:** the editor and native renderer had different contracts, and upload acceptance/save success overstated the result. The desktop foundation now corrects the first defects; the acceptance gates below still define full M0 completion.

| Task | Deliverable |
| --- | --- |
| APP-001 | Compare native Windows toolkit options with a small shell; record release-build startup, idle memory, package size and keyboard/DPI behavior. No Electron or embedded-webview frontend. |
| APP-002 | Build a compact desktop shell with Appearance, Background, Plugins and Client/status areas. Avoid the mock Discord conversation and marketing-page layout. |
| APP-003 | Connect native controls/file dialogs/image preview to the validated document and bridge; migrate existing settings without requiring a Node/browser process. |
| UPD-001 | Automatic official-release checks, bounded verified staging, native restart helper, fixed-file rollback, preserved themes and release packaging. Implemented foundation; published-version upgrade acceptance remains open. |
| APP-004 | Keep the selected theme working when the manager closes; make any tray/background behavior deliberate and lightweight. |
| QLTY-001 | Audit each control against native ranges/effect/scope. Fix opacity minima/default fallback, define explicit zero behavior and remove or document hidden role multipliers. |
| QLTY-002 | Introduce a shared capability/control descriptor and contract fixtures. Preview, validation, export and native parsing use matching supported values. |
| QLTY-003 | Add session identity, executable fingerprint, capabilities, heartbeat and revision status; distinguish parsed, resources-ready and first-presented stages. |
| QLTY-004 | UI reports saved/applying/applied/offline/rejected accurately. A stale screenshot or old status file never means connected. |
| IMG-001 | Decode and validate before accepting a replacement. Return format, dimensions, orientation, byte/pixel limits and structured errors. |
| IMG-002 | Add thumbnail, filename, dimensions, stages, cancellation, keyboard-accessible drop/paste and same-file retry. |
| IMG-003 | Normalize orientation/color and explicitly handle transparency/codecs. Retain the previous valid image until the replacement reaches a safe native state. |
| IMG-004 | Add supported fit/focal controls across schema, preview, export and native shader. Start with cover plus focal point; enable contain only when native behavior exists. |
| IMG-005 | Fix image-only reload, failed-path caching and same-file retry. Dispose obsolete native textures safely and keep an undo/last-good reference. |
| QLTY-005 | Add native visual cases for Friends, channel/chat, settings, menus, resize/DPI, media and removal; record remaining misses. |

**Done when:** the complete [editor acceptance set](research/CURRENT_EDITOR_GAPS.md#first-implementation-acceptance-set) and [native acceptance set](research/CURRENT_NATIVE_GAPS.md#proposed-m0-native-acknowledgement-and-acceptance) pass on the recorded target build. A color or image control is complete only when its real effect matches its label and its native receipt.

Implementation checkpoint: the native model/image suite passes 72 checks and the real-window smoke passes 42 checks, including shared fixtures, Unicode settings, EXIF/resize, image import/failure retention and navigation. On this workstation the smoke measured 63 ms to the first visible window and about 20 MiB working set after its actions. These are one-run development measurements, not release guarantees. Explorer drag/drop, cancellation/paste, fit/focal editing, full color management, executable-fingerprint/capability negotiation and the broad native visual matrix remain open. [Desktop evidence](research/NATIVE_DESKTOP_M0.md) records the current scope.

Suggested initial feedback budget: preview interaction within one frame; small-image validation/preview within two seconds on the test machine; native apply receipt within two seconds under normal conditions, with an explicit timeout/offline state by five seconds. These are targets to measure, not existing guarantees.

### M1 — custom-plugin foundation · P1 prerequisite

Depends on M0's honest status/capability foundation. Image UX refinements and the narrow plugin-host slice can then proceed in parallel; Oneko does not need to wait for advanced theme imports, a marketplace or every wallpaper refinement. Keep Spotify hook research parallel where it does not require unstable changes to the current client.

| Task | Deliverable |
| --- | --- |
| HOST-001 | Spike independent host vs existing-runtime adapter; record executable compatibility and licensing decision. |
| HOST-002 | Versioned bridge handshake and resource ownership. Reject unsupported commands/settings explicitly. |
| SDK-001 | Manifest, version/dependency checks, typed entry point and lifecycle API. |
| SDK-002 | Namespaced settings/storage, schema defaults, migrations and reload-required metadata. |
| SDK-003 | Managed timers, subscriptions, asset references, plugin-scoped logs and error states. |
| SDK-004 | Passive client-local pointer events and a click-through overlay surface for Oneko. |
| MGR-001 | Install an original local folder/package; inspect metadata/capabilities; enable, disable, reload and remove it. |
| MGR-002 | Safe mode, startup failure recovery, last-good state and resource cleanup when a worker exits. |
| TEST-001 | Third-party-style hello-world example using only the documented SDK; lifecycle/failure/restart tests. |

**Done when:** a plugin built outside the application source can be installed and run in native Phoenix, persists its settings across restart, cleans up on disable, and can fail without leaving the client unusable. A browser-only addon manager does not pass.

Build this as a small vertical slice: local package → managed lifecycle → one native overlay → Oneko. Add SDK surface area when a real plugin needs it, rather than building the entire future marketplace before the first useful addon.

### M2 — Oneko · P1 · first visible native plugin

- Port the pinned MIT state machine/art with required attribution. Avoid the GPL Vencord wrapper and runtime remote code evaluation.
- Implement eight-direction motion, alert/idle/scratch/sleep states and client-bound pointer tracking.
- Verify window movement, scaling, resize, minimize/resume and repeated enable/disable. Respect reduced-motion with an explicit preference.
- Keep overlay input transparent; Discord clicks, dragging, selection and focus must work normally.

**Done when:** `ONE-01` through `ONE-07` in [PRIORITY_PLUGINS.md](research/PRIORITY_PLUGINS.md#acceptance-gates) pass in the actual Phoenix window. Record idle/moving overhead; bound animation work when hidden or idle. A prototype target is roughly the upstream 100 ms animation tick, not a permanently busy render loop.

### M3 — SpotifyControls · P1 · two explicit increments

**M3a: local-player increment.** Probe Windows media-session access for the chosen packaging. Select the actual Spotify session, show real metadata/art/progress and provide only commands the session advertises. Implement play/pause, previous/next and seeking where supported. Add shuffle/repeat only if the provider exposes working operations. Mount the panel in a verified native account-panel slot.

**M3b: reference behavior coverage.** Cover the upstream settings, volume menu, previous-after-three-seconds restart behavior, cover expansion, context menus/URI preference, active-device behavior and hidden/paused visibility rules. Add a separate provider where the OS session does not supply the needed capability. GSMTC has no volume command; a process-specific audio provider or Spotify Connect provider needs its own verified implementation.

Tasks: `SPC-001` provider/access probe; `SPC-002` session/metadata/capability model; `SPC-003` native panel; `SPC-004` action/state acknowledgement; `SPC-005` seek/visibility/settings; `SPC-006` volume/additional provider; `SPC-007` reference comparison and error cases.

**Done when:** `SCO-01` through `SCO-12` in the [priority specifications](research/PRIORITY_PLUGINS.md#3-spotifycontrols) pass for each advertised provider. OS-backed metadata/playback is a useful initial subset; it is not automatically full Spotify Connect parity. Missing session/device, failed access, unavailable track fields and denied service actions have accurate states.

### M4 — SpotifyCrack · P1 · three separately verified behaviors

Begin the locator/state research during M1; implementation need not wait for every Controls refinement.

1. `SCR-IMPL-001`: capture baseline voice auto-pause, idle activity and Listen Along behavior in Phoenix.
2. `SCR-IMPL-002`: map and fingerprint the native voice auto-pause decision. Preserve manual Pause; do not approximate this with an endless Play loop.
3. `SCR-IMPL-003`: map activity's idle decision and preserve real stopped/paused states.
4. `SCR-IMPL-004`: map the Spotify profile/Listen Along eligibility path independently of the first two hooks.
5. `SCR-IMPL-005`: expose separate capability/settings states, restart requirements and reversible policy handles.
6. `SCR-IMPL-006`: run enabled/disabled, unsupported-build, connection-error and end-to-end listening checks.

The upstream defaults are `noSpotifyAutoPause=true` and `keepSpotifyActivityOnIdle=false`, both restart-required. Its local profile/product change is unconditional while enabled. It does not supply Spotify service Premium, ad removal, DRM removal or downloads.

**Done when:** `SCR-01` through `SCR-07` in the [priority specifications](research/PRIORITY_PLUGINS.md#2-spotifycrack) pass. Voice/idle success does not complete Listen Along. A client check changing does not complete the actual listening session. Unsupported locators remain unavailable with diagnostics.

### M5 — full theming and shared extension APIs · P2

- Replace coarse appearance guesses with identified UI roles and supported semantic styles where the exact build exposes them. Add typography/font assets, panel sizing, spacing and effects behind negotiated capabilities.
- Add theme packs, portable asset bundles, custom-rule editing, import diagnostics and per-surface overrides. Every unsupported selector/property is listed; imports never silently imply full CSS compatibility.
- Expand native components/slots, context menus, commands, notifications, reactive state, message/composer helpers, profile/activity and navigation APIs.
- Add a proper plugin settings UI, schema migrations, source/error inspector, scoped logs, API version checks and development reload.
- Implement selected BetterDiscord API equivalents: data, UI/components, commands/context menus, utilities, logger/network broker, events and approved patch points. DOM/React/webpack helpers require explicit translations or a clear unsupported result.

**Done when:** each implemented SDK family has a native example, lifecycle/restart tests and a published compatibility entry. M3/M4 code should use these shared interfaces rather than growing plugin-specific hidden backdoors.

### M6 — catalog port waves and compatibility · P2

Run the same assessment pipeline for every reference entry:

1. Capture exact behaviors, settings, platform variants, dependencies and licence.
2. Assign required capabilities and a feature family. Empty/unassessed data cannot count as completion.
3. Decide native port, supported subset, mapped compatibility shim or a concrete unresolved/limited outcome.
4. Implement missing shared APIs before repeating ad hoc binary hooks for individual addons.
5. Test native user behavior, cleanup/restart and relevant errors; record the target build/provider.

Port waves: appearance/fun/utilities → UI/navigation → composer/messages → profile/activity → voice/audio/media → privacy/developer and remaining platform-specific cases. Reorder by the user's actual needs and shared API payoff; the requested trio remains ahead of these waves.

**Done when:** all 168 user plugins, six core entries, 14 dependency modules and 20 platform families have explicit assessed outcomes, with implemented/limited/blocked decisions backed by evidence. A justified limitation is visible in the parity report and is not labelled full functional parity. Unavailable server data or service operations stay recorded as limitations rather than fabricated UI.

### M7 — distribution, updates, recovery and ongoing parity · P3

- Reproducible source builds, hashes and licence notices; deliberate signing/release workflow when requested.
- Native compatibility matrix and update-time capability probes; unsupported hooks remain off while ordinary launch remains available.
- Versioned addon index, package integrity, dependencies, controlled updates, rollback, export/import and optional settings sync.
- Installer/uninstaller and user documentation with project-owned data kept on the chosen physical drive.
- Refresh upstream inventories, diff additions/removals and keep a rolling compatibility queue. Consider additional desktop platforms and mobile as separate adapters.

**Done when:** fresh install, ordinary update, failed update, safe launch, backup/restore and uninstall have repeatable user-facing checks. Creating this plan does not authorize a public release, repository visibility change or automatic publishing.

## 6. Evidence and quality policy

Every feature records its client executable hash, bridge/host version, plugin version and provider capabilities. Use these distinct states:

`planned → source-assessed → implemented → host-applied → visually/behaviorally verified → regression-covered`

Store concrete limitations and test cases with each entry. A partially supported feature keeps a named gap; it cannot inherit a full green status from its parent milestone.

Verification layers:

- Contract tests for supported values, migrations and asset references.
- Image decode/orientation/transparency/limit/retry tests, including real-sized fixtures.
- SDK lifecycle, dependency, capability, disposal and failure tests.
- Browser tests for authoring controls and useful errors.
- Native observations for actual appearance, input transparency, semantic UI and policy changes.
- Session/provider tests for Spotify commands and error states.
- Measured idle/render/input overhead on recorded hardware; set final performance budgets from those baselines.

Keep personal images, live Discord screenshots, session data and detailed diagnostics under ignored project-local storage. Public documentation can describe results without publishing personal content.

## 7. Active implementation queue

Start with **APP-001/APP-002**, alongside **QLTY-001 → QLTY-002 and IMG-001 → IMG-002**, then wire the native interface to acknowledgement and image application. These replace the prototype UI and resolve misleading controls before the plugin platform expands the surface area.

In parallel with that implementation, design the versioned capability/receipt model and perform the source-only host choice spike. Do not begin mass plugin ports while native state and cleanup are unreliable.

Critical path to the first requested addon: shared values and truthful native status → minimal host/lifecycle and pointer/overlay API → Oneko. Photo workflow improvements and Spotify locator research can continue beside that path once they do not conflict with the live bridge.

There is no credible fixed delivery date for full parity yet. The native hook/slot spike and M0 acceptance results establish the cost of the remaining work. The dependency order is concrete; dates can be estimated after those gates pass.

## Supporting artifacts

- [Product goal](GOAL.md)
- [Custom-plugin platform design](PLUGIN_PLATFORM.md)
- [Machine-readable feature backlog](feature-backlog.json)
- [BetterDiscord/Vencord reference catalog](research/PARITY_CATALOG.md)
- [Oneko and Spotify plugin specifications](research/PRIORITY_PLUGINS.md)
- [Current editor/photo audit](research/CURRENT_EDITOR_GAPS.md)
- [Current native audit and host options](research/CURRENT_NATIVE_GAPS.md)
