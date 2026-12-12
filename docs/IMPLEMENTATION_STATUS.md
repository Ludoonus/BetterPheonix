# Windows implementation status

The goal is plug-and-play support for original BetterDiscord and Vencord addons on native Phoenix. Only unchanged addons that meet the [compatibility requirements](../PLAN.md#what-counts-as-compatible) count as supported. The [plan](../PLAN.md) defines the milestones. The [Vencord inventory](COMPATIBILITY_BACKLOG.csv) and [BetterDiscord inventory](BETTERDISCORD_BACKLOG.csv) are worklists.

## What works in the current checkout

- The Win32 manager detects completed native installations and prefers a running client. Advanced selection remains available. No browser runtime is bundled.
- Appearance and Quick CSS produce one native palette. The editor and developer tools use the same compiler. Eight color slots, root variables, aliases and fallbacks are available. [Plugin panels and menus](VENCORD_COMPAT.md#quick-css-on-plugin-panels) accept a separate subset of selectors and declarations. Arbitrary Phoenix selectors, layout changes to Discord and remote imports remain unsupported.
- The Background page accepts files and pasted images. It normalizes images on a worker and can undo the last replacement or removal. Fill, Fit, drag, keyboard nudging and 100–400% zoom use the same placement math as the renderer. Old themes default to centered Fill.
- Oneko ships inside the manager, including its license. User packages take precedence over bundled IDs. Use **Plugins → Add plugin...** for a [single-file script](LOCAL_PLUGINS.md) or a [folder package](LOCAL_PLUGINS.md#try-a-folder). Each enabled script uses a separate worker. Only install trusted packages. Native DLLs share the manager process.
- [BetterDiscord method patches](VENCORD_COMPAT.md#betterdiscord-method-patches) cover worker-local JavaScript functions. The fixture exercises chained callbacks on an owned prototype and the local dispatcher. Native Discord methods remain unavailable.
- The [event tests](VENCORD_COMPAT.md#check-event-delivery-from-the-portable-zip) cover declared Vencord handlers and BetterDiscord dispatcher lookup against the same Windows media session. They establish the dispatcher and media source only.
- Isolated tests exercise overlapping independent probes, stale output rejection, JS timers and lifecycle, package reloads, GPU readback, file transactions, native desktop controls and updater rollback. A green run establishes those behaviors only.

## Plugin windows without a theme connection

On Phoenix 2.0.101321 at 96 DPI, a fresh manager profile displayed one click-through Oneko window inside Phoenix. Rescanning retained the same window. A missing manual selection kept the sprite hidden. **Find again** restored it in the existing worker. Manager restart and disabling Oneko both passed. The [opt-in portable test](LOCAL_PLUGINS.md#verify-changes) checks these cases with no renderer status in the test profile.

A separate BetterDiscord plugin showed a 320 × 39 panel and a 115 × 33 text tooltip through the manager. The Windows pointer entered and left the panel with the manager minimized. No explicit test-host binding was used. These tests used the already running client. They do not establish that the client process itself was an unmodified stock launch.

A local probe called the visible-window enumerator 120 times, 25 ms apart. Median time was 0.154 ms, p95 was 0.262 ms and the maximum was 0.451 ms. The manager normally runs this check on its one-second status timer when a plugin is running or the Client or Plugins page is open. This sample excludes disk inventory, worker costs, GPU activity and presentation latency.

## Live observations on 12 December 2026

These checks used a fresh extraction of the Windows x64 preview with Phoenix 2.0.101321 at 96 DPI. The manager found the installed client automatically. After a normal exit from the tray, **Connect Phoenix** started a new session. The window measured 1,864 × 1,031 pixels. These observations apply to this build and display configuration.

| Check | Observation |
| --- | --- |
| Original build | The renderer reported activity while the chat stayed black. A two-pixel resize and restore refreshed the colors. Only 1,526 samples matched the original wallpaper check. |
| New background pass | At 0% panel opacity, 11,791 of 15,379 visible samples matched the two test colors exactly. The left, center and right regions had 2,241, 5,463 and 4,087 matches respectively. Text and controls remained visible. |
| Quick CSS and panel opacity | With a blue chat and green sidebar, 50% gave different blends over each half of the image. At 100%, 7,805 samples matched chat color `#293963` and 1,602 matched sidebar color `#386b57`. A narrow area on the left still showed the wallpaper. Remove the image to clear it completely. |
| Image framing | Fit showed the full image with margins. At 300% zoom, dragging to the left crop produced 12,049 exact purple samples and no green. The opposite crop produced 12,047 green and no purple. Reset restored the two-color view. |
| Normal launch | With Discord open the manager asked for a tray exit. After quitting, **Open Discord normally** started the detected Phoenix client with no renderer status file and left the saved configuration unchanged. |
| Restore | Removing the test image and CSS returned 12,769 samples to the original black. The saved theme, configuration and stylesheet matched the originals. |
| Separate workers | A second clean extraction found Phoenix again and started with the saved black theme. Search selected Local clock and Oneko. Both layers passed pointer hits to Phoenix. The clock showed 9,581 background pixels and 66 text pixels alone. Reloading it replaced only its worker. Oneko stayed in the same process and matched all 361 opaque sprite pixels before and after reload. Disabling both removed both workers and left no plugin frame files. |
| Custom package | Copied the [Local clock](LOCAL_PLUGINS.md) source to the extracted data folder. Its 320 × 32 panel appeared with 9,631 background pixels and 67 text pixels in the first sample. Disabling the clock removed all its sampled background pixels while Oneko remained visible. Both layers passed pointer hit testing to Phoenix and left no frame files after disable. The test then removed the example package. |
| Oneko | After enabling it in **Plugins**, a single 32 × 32 native layer followed the pointer. All 18 sampled positions were inside the client, directly above it, with input passing to Phoenix. In 17 samples every opaque pixel matched a frame of the bundled GIF. Disabling removed the layer. No plugin frame files appeared. |

The background sampler counted visible client pixels at 11-pixel intervals. The sprite check compared a 32 × 32 region to the original GIF. Neither check retained chat text or screenshots. **Resources ready** alone cannot establish visible output. The renderer now tracks successful surface resizes independently of damage rectangles and composites the background behind translucent panels. The software and hardware DirectComposition tests each checked 25,614 samples including partial redraws, suspend/resume, resize, Fit margins and aligned zoom.

Oneko uses a passive Windows layer that follows the active client. Coverage includes the original JS engine and GIF. A separate source-import test loads the unchanged Vencord TypeScript wrapper, verifies its pinned sprite and exercises start and stop three times. Arbitrary Discord UI slots remain unverified. The host test also covers hiding, resuming and ten enable/disable cycles. Mixed-DPI transitions, sustained animation cost and input latency remain unmeasured.

The first file-based clock test required a manual redraw to appear and left 52 sampled background pixels after disable. The new manager displays passive JS panels directly. The test above needed no manual redraw.

## Installing original sources

[Source import](LOCAL_PLUGINS.md#install-a-vencord-plugin) accepts a local Vencord entry or folder, compiles the static module graph offline, and stores a disabled copy. The portable UI test imports the original SpotifyControls TSX and verifies activation, [plugin-defined settings](VENCORD_COMPAT.md#shared-runtime-and-settings), worker reload, restart, removal and undo. A second test loads an independent plugin with a nested module and checks that changing the source after installation cannot change the installed copy.

In a separate development run, the installed SpotifyControls script from the extracted ZIP rendered over the Phoenix account group. Windows mouse messages reached pause, seek and play against a test-owned silent player. No actual Spotify session was used.

The [folder package tests](../native/plugins/compat/bd_package_tests.cpp) cover cached and circular CommonJS imports, JSON and CSS files, isolated copies, duplicates, settings, removal and recovery. The portable UI test starts a worker with a nested entry, checks its notice, removes it and restores the disabled folder with a user-added file. Dependencies resolve when requested. Importing source alone gives no compatibility credit.

## Original plugin evidence

- A fresh SpotifyControls import and the bundled copy both showed the track, artist and album [titles](LOCAL_PLUGINS.md#tooltips) from the upstream component in an isolated native window. Synthetic pointer input checked the delay, exact text, painted pixels and dismissal. An independent BetterDiscord fixture exercised static and bound calls, placement below a button, disabled hover, manual show and hide, detachment and worker shutdown. This does not verify mixed-DPI screens or reference-client appearance.

- In a separate native test window, the original SpotifyControls stylesheet expanded a 320 px wide panel from 123 to 155 px, then collapsed it to 123 px. The test checked an intermediate frame with Windows animations on, plus album artwork brightness and restoration using a muted test session. An independent BetterDiscord fixture checked opacity on overlapping children, reversals and timer shutdown. See [how to repeat the capture](VENCORD_COMPAT.md#panel-motion-and-visual-effects). Live Spotify behavior and a pixel comparison against Vencord remain unverified.

- [OnekoPlugin for BetterDiscord](../tests/fixtures/oneko-betterdiscord/) and the Vencord Oneko wrapper run unchanged in an isolated native window. Each test checks the offline asset, sprite transparency, shutdown and reactivation three times. The BetterDiscord wrapper runs without initializing React.
- The [BetterDiscord React and DOM tests](VENCORD_COMPAT.md#betterdiscord-rendering) use an independent fixture. The Vencord settings test declares its own account-panel wrapper and verifies it can update via a subscription. An undeclared method named `PanelWrapper` is ignored.

- On Phoenix 2.0.101321 at 96 DPI, a portable session showed Oneko at two positions near the window controls and Friends. Both frames belonged to the same JS worker. The installed engine and GIF matched the repo files byte for byte. That live run used the built-in engine. The wrapper test uses an isolated window.
- [SpotifyControls checks](VENCORD_COMPAT.md#reproduce-the-development-fixtures) use the original six upstream files. The native test checks text, cover art, five SVG icons, the timeline, timestamps and Windows mouse input. A second test changed the Pause icon color via CSS. The plugin’s own settings changed the previous-track action and applied its hover stylesheet. With the 320-pixel test width, the native window measured 123 pixels tall at rest and 155 on hover.
- In a separate live run against Phoenix 2.0.101321 at 96 DPI, Windows reported the account group at (6, 967) with size 317 × 58. The panel occupied (6, 812) through (323, 967). The original controls paused an owned silent player, sought to 0:30 of 2:00 and resumed. The layer disappeared after the session ended. This was a development probe with test artwork. Actual Spotify playback, pixel parity against the reference, integration into the sidebar layout, other locales and other scales remain open.
- [Keyboard input](VENCORD_COMPAT.md#plugin-input-and-playback) was tested with synthetic Windows messages. The original player exposed its SVG button labels and timeline through Windows accessibility. An independent BetterDiscord script canceled Enter and handled Space in a separate worker. A background probe could not obtain foreground focus over Phoenix. A user-initiated focus transfer and screen reader testing remain open.
- Quick CSS changed the background and original SVG colors in an existing SpotifyControls import over Phoenix 2.0.101321. The original Pause callback stopped playback on a muted test session. Clearing the rules restored the background on the same window. A separate worker test applied 30 edits to a BetterDiscord plugin, checked the final height and restored the starting layout. No actual Spotify account was used.
- [Timeline input](VENCORD_COMPAT.md#sliders-and-input-timing) uses the plugin’s own seek callbacks and stylesheet. A development probe loaded an earlier unchanged import over Phoenix 2.0.101321 at 96 DPI. Dragging to the middle of the 317-pixel panel moved the paused, silent Windows player to 60,205 ms of 120,000 ms. The captured handle appeared on hover and the fill changed from light gray to green. This test used synthetic mouse messages. Spotify service playback and a reference-client comparison remain open.
- A separate 100-event run on a 320-pixel test panel measured 2.88 ms median, 3.59 ms p95 and 4.59 ms p99 from hover message to successful layer update. That measurement excludes display composition, hardware input and scanout. It covers a single worker on this machine. The full performance comparison in [PLAN.md](../PLAN.md) remains open.
- [Plugin-owned menus](VENCORD_COMPAT.md#plugin-owned-context-menus) work in the native test host. A separate development probe ran the previous preview’s unchanged SpotifyControls import against Phoenix 2.0.101321 at 96 DPI with an owned silent session. Right-clicking the cover at (27, 26) on the 317 × 155 panel opened a 240 × 141 popup there. The probe verified artwork pixels and dismissal. Song and artist IDs, live link handling and visual comparison with the reference client remain unverified.
- SpotifyCrack is unsupported. Its Webpack patches have no corresponding target in this host.

## Preliminary idle comparison

One 45-second run per configuration followed a 12-second warm-up in a freshly opened Phoenix session. The manager was closed. The themed runs used the same test image at 100% background and 0% panel opacity. Counters cover the main client process. CPU is the average percentage of one logical core. Memory is the median of 46 readings in MiB. Process write bytes include unrelated Discord activity and are not a disk trace.

| Configuration | CPU | Private | Working set | Write bytes |
| --- | ---: | ---: | ---: | ---: |
| Open Discord normally | 3.78% | 158.64 | 255.59 | 1,124,096 |
| Wallpaper, original status frequency | 4.27% | 160.28 | 260.12 | 2,117,081 |
| Wallpaper, coalesced status | 4.06% | 157.70 | 257.55 | 1,812,269 |

The status writer went from 20 changes over 7.03 seconds to three over 6.31 seconds between observed timestamps. It still sends new revisions and errors on the next check. The final CPU difference of +0.28 percentage points exceeds the proposed +0.2 target. A single run cannot establish a memory saving, attribute CPU changes to one optimization or pass the [performance gates](../PLAN.md#performance-gates-for-every-milestone). The longer alternating comparison, frame timing, GPU, input latency, wakeups and plugin workloads remain open.

## Plugin process sample

With the black theme, manager minimized and both plugins visible, four concurrent probes sampled 45 seconds after a 12-second warm-up. Both layers were still visible at the end. CPU time stayed below the counter resolution for all three BetterPhoenix processes. The sum of their median private memory readings was 7.63 MiB. Working sets can include shared pages. This does not measure added CPU or memory inside Phoenix.

| Process | CPU, one logical core | Median private MiB | Median working set MiB | Write bytes |
| --- | ---: | ---: | ---: | ---: |
| Manager | Below resolution | 2.98 | 19.69 | 0 |
| Local clock | Below resolution | 2.37 | 12.98 | 0 |
| Oneko | Below resolution | 2.28 | 13.59 | 0 |
| Phoenix | 4.30% | 157.99 | 256.95 | 455,551 |

## Upgrade rehearsal

The [Windows upgrade test](UPDATES.md#rehearse-an-upgrade-before-release) used the public v0.1.4 archive and a local 0.1.5 candidate. The old helper rejected a changed notice, then installed all eight verified files after restoration. The new manager reopened with the same named theme, background and opt-out. The test also seeded preview-format Quick CSS, a user package with the built-in Oneko ID and a stored value. The user package started disabled, recovered the value through `localStorage`, wrote a new value and stopped. The managed resources refreshed separately.

A regression check found a detached helper left behind on successful restart. The new manager waits on its update worker for the identified process to finish, verifies the completed transaction belongs to the current GUI and removes that temporary executable. A lookalike file survived. This run used local candidate responses. A live update from the public release channel remains unverified.

## Build and manager measurements

The earlier panel preview ZIP had SHA-256 `f9111461b631dc75afc602854c76f0850d4586a4925511bd36c8a1de537ba0ec`. It is an unsigned development build with the existing 0.1.4 version. It passed 26 recorded native checks, including 80 GUI checks, hardware and WARP pixel readback, and 240 offline updater transaction assertions. The packaging check verified all 11 files, launched a clean extraction and confirmed the bundled Oneko files. Offline transactions do not establish an upgrade from a published release.

The plugin preview ZIP had SHA-256 `299403fd418defd72c39165b7ad511b227d65105c05e0a675fb42f8096e9673d`. It passed 26 checks including 100 GUI assertions. The portable UI test started WelcomeBack alongside Oneko, terminated the test-owned WelcomeBack worker, verified that Oneko continued and restarted the manager. WelcomeBack remained disabled and its saved start count survived. The bundle still reports 0.1.4 and is an unsigned local build.

An earlier extracted manager build took a separate 30-second idle sample after a five-second warm-up. With updates off, no enabled plugins and no connected client in its disposable workspace, private memory stayed between 2,568 and 2,600 KiB. Working set ranged from 16,756 to 16,776 KiB. The process held 186 handles and recorded zero write bytes. Process CPU time stayed below the counter resolution. This sample cannot establish the incremental cost of themed Discord.

To repeat after a default desktop build, run the following command from the checkout. It opens a fresh instance, writes CSV to standard output and cleans up its own test workspace. The last two numbers specify warm-up and sampling durations in seconds.

```powershell
rtk proxy .\build\desktop\manager-idle.exe .\build\desktop\dist\betterphoenix.exe .\build\desktop 5 30
```

For an already running native client, use the same probe with its process ID. The probe reads Windows process counters and leaves the client running. Collect the stock run after **Open Discord normally** and the themed run after **Connect Phoenix**, closing the manager before each run. Replace the example PID each time.

```powershell
rtk proxy .\build\desktop\manager-idle.exe --client 12345 60 300
```

For a live manager or one of its enabled workers, substitute `--manager` for `--client`. Use the PID of each `betterphoenix.exe` process and collect their counters concurrently.

Calculate percentage of one logical core by dividing the final cumulative CPU ticks in 100 ns units by elapsed milliseconds and then by 100. Repeat longer runs when the counter is too coarse.

The [local plugin example](LOCAL_PLUGINS.md) exercises a real package through the host with a test window. The test suite also interrupts an infinite loop, disables the affected package, verifies removal of the runtime and repeats enable and disable 100 times. Tests of fault recovery do not establish a security sandbox.

## Next acceptance tests

1. Repeat the palette and two-color wallpaper checks across more Phoenix builds. Measure the rail, sidebar and chat separately after scrolling, resizing, restarting and changing scale. Keep the visible check independent of the status file.
2. Verify a selectable, keyboard-accessible native control and a selected-row-only style with a same-colored negative control. Geometry or color alone cannot establish a semantic role.
3. Measure unmodified versus modified Phoenix under identical workloads. Record CPU, private memory, frame latency, input latency, idle wakeups and disk writes. Recheck frame traffic for each new plugin type.
4. Measure long-running JS workers and test recovery after storage failures. Native DLLs remain in process. Check Oneko across displays with different scale factors. Verify the original SpotifyControls layout, placement, pointer input and real provider behavior against the reference.
5. Exercise clean setup, updates, rollback and recovery on a separate Windows profile. Publish a signed-off preview only after the applicable release checks pass.
