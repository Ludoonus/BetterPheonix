# Write a local plugin

Start with [Local clock](../examples/local-clock/index.js). The example uses only the Windows manager's embedded QuickJS runtime. It displays the system time and needs no online service. The plugin API is experimental. It currently shares the manager process. Only run code you trust.

## Install the example

1. Open BetterPhoenix once so it creates its data folder.
2. Copy the entire `examples/local-clock` folder into `data/plugins/` beside the extracted app. Create `plugins` if needed. From a source checkout running with `npm start`, use `plugins/local-clock/` in the project root instead.
3. Confirm that `local-clock/plugin.json` and `local-clock/index.js` sit together, without another nested folder.
4. Open **Plugins**, select **Local clock**, and choose **Enable / Disable**. If Plugins was already open, switch pages and come back. Leave the manager open while using plugins.
5. Disable the plugin before editing its files. Enable it again to load the new code. To uninstall, disable it and remove only the copied folder.

**Running** means the host started the package. The clock needs a connected visible Phoenix window to paint. Full in-client visibility still depends on the client build and its composition path. If a package prevents startup, close the manager and move that package out of the plugins folder.

Local clock uses a passive text layer. Oneko uses a sprite layer. Both follow the Phoenix window and let clicks pass through. Visual plugins cannot insert interactive controls into Discord yet. Multiple text panels currently share the same position.

## Create your own

Copy the [manifest](../examples/local-clock/plugin.json). Give the folder and `id` a new, unique lowercase name using letters, numbers and hyphens. Set a display name and version. Keep `runtime` set to `js`, `api` at 1 and `capabilities` at 4 for this visual example. The manager stores the enable switch in an adjacent `state.json`. Leave that file out of shared packages.

The entry script exports an object with `start()` and `stop()`. Both methods receive that object as `this`. Create UI in start, retain references to it and your timer IDs, then remove the UI and clear your timers in stop. Use a self-contained script without external modules.

| API | Current behavior |
| --- | --- |
| `document.createElement`, `document.body` | A small native tree with append, insert and remove. It cannot query Discord's UI. |
| `textContent`, `style.background`, `style.height` | Text rows rendered into a 320-pixel-wide surface. The current painter stacks rows vertically. |
| `setInterval`, `setTimeout` and their clear functions | A shared 100 ms tick per plugin. Hosted ticks pause when the client is unavailable, minimized or hidden. |
| `requestAnimationFrame`, `cancelAnimationFrame` | One-shot callbacks on host ticks. Multiple callbacks can run in order, and each is cancellable. |
| `localStorage` and `BdApi.DataStore` | Limited to the current runtime. Values disappear on unload. |

The host caps JS heap usage at 64 MiB per runtime, entry scripts at 8 MiB, and pending timers and animation callbacks at 4,096 each. The JS interrupt checks allow 500 ms for source evaluation, 250 ms for each lifecycle invocation, and 50 ms for a tick. These checks run inside the interpreter. They cannot interrupt a blocking native call. Native DLLs run with the manager's privileges. The [platform design](PLUGIN_PLATFORM.md) describes the remaining isolation work.

## Verify changes

Run `npm run build:desktop` on Windows. The package test copies this example into a disposable workspace, checks its text and visibility, hides and restores the test window, and stops and restarts the package. See [real-client observations](IMPLEMENTATION_STATUS.md) for the extracted app.
