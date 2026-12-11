# Priority plugin specifications

Research date: **2026-12-10, America/New_York**. This is a source-backed implementation specification, not a claim that these plugins run in BetterPhoenix.

All three requested plugins are **P1**. Oneko is the first visible native plugin. SpotifyControls can ship an explicitly limited local-player increment before SpotifyCrack's native policy hooks are understood; SpotifyCrack remains a parallel P1 research and implementation track.

## Source baseline

Vencord source is pinned to commit [`d2ca11f59747f1c4fb7c10a3fee62c2ef40186f2`](https://github.com/Vendicated/Vencord/tree/d2ca11f59747f1c4fb7c10a3fee62c2ef40186f2), rather than a moving `main` branch. The source commit is dated 2026-12-08. The inspected files and hashes are retained locally under `.local/research/priority-plugins/`.

| Reference | What it establishes |
| --- | --- |
| [Oneko wrapper](https://github.com/Vendicated/Vencord/blob/d2ca11f59747f1c4fb7c10a3fee62c2ef40186f2/src/plugins/oneko/index.ts) | Start/stop behavior and pinned external engine/asset |
| [SpotifyCrack](https://github.com/Vendicated/Vencord/blob/d2ca11f59747f1c4fb7c10a3fee62c2ef40186f2/src/plugins/spotifyCrack/index.ts) | Exact three client-side changes and two settings |
| [SpotifyControls entry point](https://github.com/Vendicated/Vencord/blob/d2ca11f59747f1c4fb7c10a3fee62c2ef40186f2/src/plugins/spotifyControls/index.tsx) | Settings, account-panel mounting and Discord source patches |
| [SpotifyControls store](https://github.com/Vendicated/Vencord/blob/d2ca11f59747f1c4fb7c10a3fee62c2ef40186f2/src/plugins/spotifyControls/SpotifyStore.ts) | Player state, commands, active-device targeting and Spotify API transport |
| [SpotifyControls player](https://github.com/Vendicated/Vencord/blob/d2ca11f59747f1c4fb7c10a3fee62c2ef40186f2/src/plugins/spotifyControls/PlayerComponent.tsx) and [seek bar](https://github.com/Vendicated/Vencord/blob/d2ca11f59747f1c4fb7c10a3fee62c2ef40186f2/src/plugins/spotifyControls/SeekBar.ts) | Metadata, menus, timeline behavior and visibility rules |

These are Electron/web plugins. Their DOM, React, webpack patches and Flux stores are not present merely because Phoenix can be launched with a theme DLL. The current D3D11 recoloring adapter provides neither a general plugin runtime nor semantic application hooks.

## 1. Oneko

### Observed Vencord behavior

The wrapper downloads a pinned `oneko.js`, substitutes a pinned sprite URL, bypasses the upstream reduced-motion early return and evaluates the script. Disabling removes the `oneko` element. The underlying [MIT engine](https://github.com/adryd325/oneko.js/blob/c4ee66353b11a44e4a5b7e914a81f8d33111555e/oneko.js) follows the pointer inside the browser viewport with a 32-pixel cat, eight walking directions, alert, idle, scratching, tired and sleeping frames. Its logical animation tick is approximately 100 ms; the sprite is noninteractive and pixelated.

The wrapper declares no plugin settings. Optional size/speed or motion settings in BetterPhoenix would be additions, not existing Vencord options.

### Native implementation contract

- A plugin instance owns an overlay node attached to the selected Phoenix client window, an atlas asset, pointer subscription and animation timer. A cat rendered only in the studio is a preview, not native delivery.
- Track pointer coordinates within that client window. Clip the sprite to client bounds, preserve DPI-aware coordinates, and keep the overlay click-through and outside the tab/focus order.
- Pause rendering when the client is minimized, hidden or destroyed. Resume without duplicating resources. Cover movement, resize, monitor changes and multiple Phoenix windows explicitly.
- Package the pinned engine behavior and art locally. Runtime enable must work offline; it must not download/evaluate remote JavaScript.
- Honor reduced-motion by default and expose an explicit animation preference if desired. This deliberately improves on the wrapper's forced-animation behavior.
- Plugin stop/uninstall must dispose every node, texture, timer and pointer subscription. Repeated enable/disable must not accumulate event listeners.

Proposed capabilities: `ui.overlay`, `input.pointer.window`, `assets.read`, and managed timers. These are proposed BetterPhoenix SDK names, not existing Phoenix symbols. Oneko does not need account, message, network or global keyboard access.

### Acceptance gates

| ID | Acceptance check |
| --- | --- |
| ONE-01 | Enable in the real Phoenix window: exactly one cat appears and follows pointer movement in all eight directions. A browser-only screenshot does not pass. |
| ONE-02 | Pointer stops: idle/alert/sleep/scratch transitions run; movement resumes correctly without leaving client bounds. |
| ONE-03 | At 100%, 150% and 200% display scaling, and after move/resize/maximize, pointer alignment and clipping remain correct. |
| ONE-04 | Click, drag, text selection and keyboard focus reach Discord normally underneath the sprite. |
| ONE-05 | Disable/re-enable ten times: one instance, no leftover timer, pointer handler or texture; minimize stops unnecessary animation work. |
| ONE-06 | Reload/restart/crash recovery restores the saved enabled state once; plugin stop and safe mode leave no overlay. |
| ONE-07 | Offline launch works; reduced-motion behavior and any added size/speed setting match their labels. |

### Assets and licensing

The [engine licence](https://github.com/adryd325/oneko.js/blob/c4ee66353b11a44e4a5b7e914a81f8d33111555e/LICENSE) is MIT. The [referenced sprite](https://github.com/adryd325/oneko.js/blob/14bab15a755d0e35cd4ae19c931d96d306f99f42/oneko.gif) is a 256×128 GIF, 3,316 bytes; SHA-256 `f4c5688eb8ee6f22b08ab8df361222307dc6fe2d5bdcfa12582cea694707e66d`. Its pinned revision also retains the MIT notice. Keep adryd's attribution and notices with any adapted engine/art. The Vencord wrapper is GPL-3.0-or-later; it is unnecessary to copy that wrapper to implement this native behavior.

## 2. SpotifyCrack

### Exact source scope

The name is broader than the implementation. The inspected source changes three Discord client behaviors:

1. It changes the product value used in Discord's Spotify profile update so the client treats that profile as Premium, supporting the plugin's advertised free Listen Along flow.
2. `noSpotifyAutoPause`: default **true**, restart required; it bypasses Discord's auto-pause function.
3. `keepSpotifyActivityOnIdle`: default **false**, restart required; it removes the client's idle condition from the activity visibility decision.

It contains no ad blocker, Spotify client patch, DRM removal, track downloader or server-side subscription grant. The profile change is unconditional when the plugin is enabled; it is not a third setting. These distinctions come from the [actual plugin source](https://github.com/Vendicated/Vencord/blob/d2ca11f59747f1c4fb7c10a3fee62c2ef40186f2/src/plugins/spotifyCrack/index.ts), not from its name.

### Native integration work

- Identify the tested Phoenix build's connected-Spotify profile, Listen Along decision, auto-pause policy and idle/presence decision paths. Capture baseline behavior first. No native function names or offsets are established by this research.
- Expose narrow policy hooks in a versioned native adapter. Match the executable fingerprint and verify hook preconditions before enabling each feature. Third-party scripts should not need arbitrary process-memory write access.
- Keep the three capabilities separate. One discovered hook does not imply all three features work. An unsupported setting must be disabled with a reason, not saved as a successful native change.
- Preserve actual subscription information separately from any local compatibility decision. A denied playback request must remain an error; client profile spoofing does not establish Spotify service permission.
- Restore original policies on plugin disable and handle restart-needed settings honestly. Repeatedly issuing Play after every pause is not an equivalent implementation: it can override deliberate user pauses and hide the actual cause.

### Per-feature acceptance gates

| ID | Acceptance check |
| --- | --- |
| SCR-01 | Plugin disabled: record native baseline for a connected Spotify account, Listen Along UI, sustained voice transmission and idle activity. Do not infer behavior from the Electron implementation. |
| SCR-02 | `noSpotifyAutoPause=true`, after any required restart: sustained microphone transmission beyond the baseline trigger does not cause Discord's Spotify auto-pause. Revert to false: baseline behavior returns. Manual Spotify Pause still works in both states. |
| SCR-03 | `keepSpotifyActivityOnIdle=false`: default presence behavior remains. Set true and restart if needed: the activity remains during actual idle while the track is playing. Paused/stopped playback must not become a permanently fabricated activity. |
| SCR-04 | Listen Along path: on an eligible test account/device pair, verify UI eligibility, join, track changes and leave end to end. Distinguish a client check removed from a completed working listening session. |
| SCR-05 | Any Spotify 401/403, missing device or connection failure produces an accurate state. No fabricated Premium success or retry loop. |
| SCR-06 | Unsupported client hash or failed hook probe disables only the affected feature; normal Discord voice, activity and Spotify controls remain intact. |
| SCR-07 | Disable, safe mode and relaunch restore original policies without editing installed client files. |

[Discord's auto-pause documentation](https://support.discord.com/hc/en-us/articles/115002872212-Spotify-Auto-Pause) describes a trigger after 30 seconds of microphone transmission while Spotify plays. Use this as a baseline test hypothesis and verify the actual Phoenix behavior; do not assume unchanged internals.

## 3. SpotifyControls

### Source behavior to preserve

The Vencord plugin mounts a player above the account panel. It shows track, artists, album, cover art and elapsed/total time; supports cover expansion, copy/open metadata menus and album-cover viewing; and offers play/pause, previous/next, seek, shuffle, repeat and a volume menu. It hides when no track or active device is available, and after five paused minutes.

Its settings are `hoverControls=false`, `useSpotifyUris=false`, and `previousButtonRestartsTrack=true`. With the last option enabled, Previous seeks to zero when elapsed time exceeds three seconds. Disabling it always requests the preceding track. The store uses Discord's Spotify socket, credentials and Flux events, then sends requests to Spotify's player API; its webpack patches also expose POST requests, retain shuffle/repeat state and avoid a duplicate skip caused by a 202-response handling path. These dependencies need a different native adapter; neither a mock player card nor global media hotkeys reproduce them. [Entry point](https://github.com/Vendicated/Vencord/blob/d2ca11f59747f1c4fb7c10a3fee62c2ef40186f2/src/plugins/spotifyControls/index.tsx), [store](https://github.com/Vendicated/Vencord/blob/d2ca11f59747f1c4fb7c10a3fee62c2ef40186f2/src/plugins/spotifyControls/SpotifyStore.ts), [player](https://github.com/Vendicated/Vencord/blob/d2ca11f59747f1c4fb7c10a3fee62c2ef40186f2/src/plugins/spotifyControls/PlayerComponent.tsx).

### Delivery increments and capability boundaries

| Increment | Deliverable | Explicit limit |
| --- | --- | --- |
| SC-A: Windows transport probe | Enumerate media sessions, identify Spotify by source identity, observe metadata/playback/timeline and advertised controls. | Research result only; no visible plugin or Spotify Connect parity yet. |
| SC-B: local-player plugin | Real native panel/overlay mounted to Phoenix, backed by the selected local Spotify session; show supported metadata and execute supported commands. | Local session only. OS metadata may lack canonical track/artist/album IDs and links. Spotify desktop support must be measured. |
| SC-C: richer local behavior | Seek, shuffle and repeat where the session exposes them; metadata links when canonical IDs are actually available; an explicit per-app volume adapter if validated. | No general GSMTC volume method; never silently substitute system-master volume. |
| SC-D: connected-device parity | Authorized Spotify Connect transport, active device targeting, canonical IDs/links, remote devices and accurate error handling. | Additional authorization/provider work and service capabilities apply; SC-B must not be advertised as this increment. |

The [Windows session API](https://learn.microsoft.com/en-us/uwp/api/windows.media.control.globalsystemmediatransportcontrolssession) exposes media properties, playback/timeline information and Try-style playback, seek, shuffle and repeat requests. [Its controls object](https://learn.microsoft.com/en-us/uwp/api/windows.media.control.globalsystemmediatransportcontrolssessionplaybackcontrols) reports which commands a session enables. The [session manager](https://learn.microsoft.com/en-us/uwp/api/windows.media.control.globalsystemmediatransportcontrolssessionmanager) enumerates sources and documents `globalMediaControl`; validate API access for the chosen application packaging. A Try call returning false is a failed command, not a confirmed UI change.

Spotify's documented Web API [play](https://developer.spotify.com/documentation/web-api/reference/start-a-users-playback), [seek](https://developer.spotify.com/documentation/web-api/reference/seek-to-position-in-currently-playing-track) and [volume](https://developer.spotify.com/documentation/web-api/reference/set-volume-for-users-playback) endpoints require Premium and the playback-modification scope. Therefore a local profile flag is not a promise of successful Web API playback. If a later provider needs authorization, use a deliberate user connection flow; do not extract browser or Discord session credentials.

### Acceptance gates

| ID | Acceptance check |
| --- | --- |
| SCO-01 | The panel is visible in real Phoenix and reflects a real selected Spotify session's track, artist, cover and play state. A studio-only card does not pass. |
| SCO-02 | Start/close Spotify and switch tracks, pause, resume and end playback: the panel updates, clears stale art and recovers without restarting Discord. |
| SCO-03 | Play/Pause/Previous/Next affect only the selected Spotify session. A simultaneous browser/video session remains untouched. Confirm resulting state; do not count optimistic button animation as command success. |
| SCO-04 | Seek uses the correct timeline units and bounds, updates after the provider confirms, and is disabled when not supported. Stale seeks cannot apply to a newly changed track. |
| SCO-05 | Shuffle/repeat states match the provider; off/context/track repeat semantics are explicit. Missing or rejected capabilities disable the control with a clear reason. |
| SCO-06 | `hoverControls=false`: controls are visible. True: they appear on hover and keyboard focus without becoming inaccessible. Setting persists across reload. |
| SCO-07 | `useSpotifyUris=false`: available links use web URLs. True: use valid Spotify URIs when the app handler exists; missing IDs/handlers get an honest fallback. No invented track links. |
| SCO-08 | `previousButtonRestartsTrack=true`: at >3 seconds, Previous restarts; at <=3 seconds, it requests the prior track. False: it always requests the prior track. Exercise both provider success and failure. |
| SCO-09 | Volume has a documented scope/provider. Changing it affects only the selected player/device, reflects confirmation, and cannot change the master volume as an unnoticed fallback. |
| SCO-10 | Album expansion, image view and copy/open menus work when metadata permits. Local tracks, missing art, long names and multiple artists remain usable. |
| SCO-11 | No active track/device gives an empty/disconnected state; pausing for five minutes follows the selected compatibility behavior, and resume restores the panel. |
| SCO-12 | Expired authorization, unavailable device, provider rejection, rate limit and disconnect produce bounded recovery with accurate controls. Events/timers and panels are fully removed on disable. |

## Shared architecture gates before calling these custom plugins

1. A real plugin manager loads a local package with manifest, API version, entry point, capabilities, settings schema and declared dependencies. It reports unsupported APIs instead of silently succeeding.
2. Every instance has managed `start`, `stop`, events, timers, assets, settings and UI resources. Errors are attributed to the plugin; safe mode starts Phoenix with extensions disabled.
3. Native rendering and input APIs can mount an overlay and a panel in the real client. A window-relative overlay is an initial adapter; a semantic account-panel insertion is a separate capability, with compatibility status displayed accurately.
4. Media operations go through an explicit provider contract returning capabilities, state revisions and command results. SpotifyCrack uses a distinct native policy-hook contract; it is not a media button feature.
5. Third-party source compatibility has a separate API-coverage matrix. Loading BetterPhoenix custom plugins does not mean arbitrary `BdApi`, React, DOM, Node or Vencord webpack plugins run unchanged.
6. Port the actual pinned original plugin source and assets, retaining its licence and attribution. Independently written lookalikes are not accepted by the user. Native adapters and traceable source-to-native translations must preserve the original behavior and provide per-feature parity evidence. Vencord files remain GPL-3.0-or-later; the independent Oneko engine/art retain MIT; original BetterPhoenix host code remains Apache-2.0. Do not relicense third-party code or assets. Ask before substituting a different design.

## Remaining unknowns

- Stable Phoenix mounting points for panels and declarative UI; input, accessibility and redraw behavior of the chosen native overlay.
- Runtime/media permissions and Spotify session capabilities on the target Windows packaging; GSMTC alone does not establish Connect device control, full IDs or volume.
- Phoenix locations and reversibility of Listen Along/profile, voice auto-pause and idle activity policies on each supported executable hash.
- Whether the full Listen Along behavior succeeds under actual account/device/server constraints after local checks are changed.
- The licence/distribution approach if upstream GPL code is later reused rather than independently implemented.

No plugin implementation, credential access, signed-in media action or native hook mutation was performed for this research. Evidence is static source/API documentation; the acceptance gates require later runtime observations.
