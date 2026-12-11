# Current support

BetterPhoenix is an **early source preview**. Its Windows desktop app runs natively with Win32/GDI+ and Windows image/JSON APIs. It has no embedded browser or Node.js runtime dependency. The optional browser studio is development tooling.

## Platform scope

- **Desktop manager:** precompiled portable Windows 10/11 x64 app from [Releases](https://github.com/Ludoonus/BetterPhoenix/releases); adjacent data is created on first launch. Developer builds use installed MSVC/SDK tools.
- **Native renderer:** Windows x64 with an available Phoenix client and compatible D3D11 rendering path.
- **Observed native build:** Phoenix `2.0.101321`; Ember palette observed on its signed-in Friends screen. This does not establish support for every screen or subsequent update.
- **Other platforms:** not implemented. Electron, browser Discord and mobile use different adapters.

## Controls and images

| Feature | Implemented behavior | Scope / remaining gap |
| --- | --- | --- |
| Desktop controls | Native preset/color dialogs, name, rounding, image picker/drop, opacity, save/export and client discovery | Custom-plugin controls await the runtime |
| Eight palette colors | Shared versioned theme document and native tokens | Graphics matching/geometry heuristics can miss or group elements; no semantic selectors |
| Local wallpaper | Full desktop WIC decode; normalized PNG; source-name/dimension metadata; preview | Centered cover crop; fit/focal editing remains planned |
| Background opacity | 0–1 inclusive, including explicit zero | Visual coverage across all client surfaces is incomplete |
| Panel opacity | Uniform configured alpha cap on matched panels; 0–1 inclusive | Intrinsically translucent quads retain their lower alpha; full-window structural backdrop stays transparent over wallpaper |
| Corner scale | 0–2 inclusive | Scales eligible existing radii; does not round square/excluded large-radius elements |
| Image replacement | Decode/resource preparation keeps the prior valid image on failure; image-only changes are watched and failed files can be retried | Native media/crop/DPI visual matrix remains incomplete |
| Transparency | Desktop normalization and renderer compositing honor image alpha | Full color-profile management remains planned |
| Blur, density and text size | Retained in shared documents for development preview | Not exposed as native desktop controls or exported as these native effects |

Desktop imports accept a source up to **20 MiB / 32 megapixels**, apply supported EXIF orientation and normalize to PNG with a longest edge of at most **4096 pixels**. Available Windows WIC codecs determine input formats. Animated sources use their first frame. Invalid replacements preserve the prior selection and cannot be saved/exported as new valid assets.

The optional development studio retains a legacy signature-based upload route. It does not provide the desktop's full decoding contract. Historical defects and acceptance work are recorded in the [editor audit](research/CURRENT_EDITOR_GAPS.md) and [native audit](research/CURRENT_NATIVE_GAPS.md); those documents describe the baseline, not a claim that every finding remains open.

## Native feedback

Saving writes a unique revision into the renderer configuration. An atomic live status file includes session/PID/process-creation identity, heartbeat, revision, resource stage and effective settings/scope. The desktop validates process identity and heartbeat freshness, and reports applied only for the exact requested revision in a successful visible Present/Present1 frame. Test, minimized and occluded presentations do not acknowledge a new revision.

A stale status file or historical screenshot cannot establish a live connection. A current presentation receipt establishes that stage of the renderer pipeline; it does not prove every visual element matches its intended role. Multi-surface screenshots and behavior checks remain necessary.

## Plugins

The native custom-plugin host is **planned**. Oneko, SpotifyControls and SpotifyCrack are source-assessed priorities, not installed or working addons. Existing BetterDiscord DOM/React plugins and Vencord webpack patches cannot run unchanged in GPUI.

The inventory covers 168 top-level Vencord plugins, six core plugins and 14 internal API modules. See the [priority specifications](research/PRIORITY_PLUGINS.md), [SDK design](PLUGIN_PLATFORM.md) and [delivery plan](PLAN.md).

## Interpreting checks

| Evidence | What it establishes |
| --- | --- |
| JavaScript/shared fixtures | The tested document contracts and file/API flows |
| Native model/image tests | Windows JSON/WIC validation, EXIF/resize, persistence, portable assets and status consumers |
| Native window smoke | The actual manager's tested controls, save flow, image import and failure retention |
| Renderer unit modes | CSS/config/alpha and image resource contracts in the tested cases |
| Launcher dry-run | Selected executable/DLL/data files meet the checked requirements |
| Current presented receipt | A matching revision reached a successful visible native frame |
| Native screenshot/behavior check | The observed appearance/action on that specific client build and screen |

Build and test evidence is retained in the project-local build receipt and logs. M0 remains open until the broader visual and image UX acceptance set passes.
