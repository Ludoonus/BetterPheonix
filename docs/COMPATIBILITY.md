# Current support

BetterPheonix is an **early preview**. This page separates current implementation from observations and future work.

The product target is a lightweight native desktop manager. That GUI has not shipped; the current source includes a native renderer/CLI and an optional browser-based development prototype.

## Platform scope

- **Development prototype:** Node.js 22+ and a modern browser. CI checks the JavaScript modules and behavior on Windows/Linux with Node 22/26; this is not the future desktop frontend.
- **Native renderer:** Windows x64 with an available Phoenix client and compatible D3D11 rendering path.
- **Observed native build:** stable Phoenix `2.0.101321`; Ember palette observed on its signed-in Friends screen. This is a narrow observation, not support for every screen or subsequent update.
- **Other native platforms:** not implemented. Electron, browser Discord and mobile do not use this Windows renderer.

## Controls

| Control | Native state | Known scope / gap |
| --- | --- | --- |
| Eight palette colors | Implemented and narrowly observed | Graphics matching/geometry heuristics can miss or group elements; semantic selectors are not implemented |
| Local wallpaper | Experimental | PNG decoding/reload exercised; full compositing, crop and media-preservation checks remain incomplete |
| Background opacity | Implemented with contract defect | Editor allows 0–1; native parsing rejects values below 0.05 and falls back |
| Panel opacity | Implemented with contract defect | Editor allows 0–1; native parsing rejects values below 0.25, with additional role-based multipliers |
| Corner rounding scale | Partial | Affects eligible existing radii; square or excluded large-radius elements may not change |
| Blur | Preview only | Not exported as a native effect |
| Message spacing | Preview only | No native layout integration yet |
| Preview text size | Preview only | Not the backend's separate font configuration |

The image endpoint currently recognizes file signatures without fully decoding them before acceptance. Failed native replacements, transparency, EXIF orientation, retry and image-only reload also have known gaps. Prefer ordinary PNG/JPEG files while diagnosing native behavior. The full findings and next fixes are in the [editor audit](research/CURRENT_EDITOR_GAPS.md) and [native audit](research/CURRENT_NATIVE_GAPS.md).

## Plugins

The native custom-plugin host is **planned**. Oneko, SpotifyControls and SpotifyCrack are source-assessed priorities, not installed or working addons in this build. Existing BetterDiscord DOM/React plugins and Vencord webpack patches cannot be loaded unchanged into GPUI.

The reference inventory is a planning artifact: 168 top-level Vencord plugins, six core plugins and 14 internal API modules. See the [priority specifications](research/PRIORITY_PLUGINS.md), [SDK design](PLUGIN_PLATFORM.md) and [roadmap](PLAN.md).

## Interpreting checks

| Evidence | What it establishes |
| --- | --- |
| Syntax/unit/API tests | The specific tested JavaScript contracts and file/API flows |
| Native compilation and unit modes | The selected compiler/SDK can build the source and the native configuration checks pass |
| Launcher dry-run | Selected executable/DLL/data files meet the checked requirements |
| Image-load log | Decode/resource preparation reached the logged stage |
| Native screenshot/behavior check | The observed appearance or action on that specific client build |

The current studio does not have a live native revision acknowledgement protocol. A saved file or historical verification message does not prove every current control reached the running client. Repairing that feedback is the first implementation milestone.
