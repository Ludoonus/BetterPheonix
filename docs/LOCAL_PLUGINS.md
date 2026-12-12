# Install or write a local plugin

Use the [Windows source build](GETTING_STARTED.md) for these steps. Install only plugins you trust. You can minimize BetterPhoenix while using plugins. Closing the manager stops them.

Windows plugin panels follow the [open Phoenix window](GETTING_STARTED.md#start-a-plugin). You can start an addon before Discord. If you minimize or close the client, its overlays hide until a matching visible window returns.

## Install a Vencord plugin

Use the Windows build from this checkout. A previous release may only offer the BetterDiscord file picker.

1. Keep the plugin's source folder together, including its local imports and stylesheets. If you downloaded a repository ZIP, extract it first.
2. Drop the individual plugin folder onto BetterPhoenix, or choose **Plugins → Add plugin...** and select its **index.ts** or **index.tsx**. JavaScript and JSX entry points are accepted too.
3. Check the plugin name and access label. **Media information** lets the plugin receive Windows playback updates. **Media controls** also lets it send supported playback commands. Choose **Enable** only if you trust the source.
4. **Disable** stops the worker. To install a changed source folder, choose **Remove**, then add the folder again. **Undo remove** restores the archived copy with its switch off.

For a first test, use [Oneko's original wrapper](../tests/fixtures/bd-package/ts-fixture/index.ts). Disable the built-in Oneko first to avoid two cats. The app supplies the pinned script and GIF offline. For the player, drop the [SpotifyControls source folder](../plugins/spotify-controls-js/upstream/) or select its `index.tsx`. The player needs a compatible Windows media session and a visible Phoenix account row. [Current limitations](VENCORD_COMPAT.md#placement-in-phoenix) include English account labels and an overlay that can cover the sidebar. SpotifyCrack cannot run because its Webpack patch target is unavailable.

The importer compiles local static imports once and stores a compiled `vc-<name>.vencord.js` copy under **Open folder**. The source remains untouched. Changes to the source folder require a new import. A missing module, unsupported alias or import outside the chosen folder stops installation. A plugin can also fail when enabled if it needs unsupported runtime APIs. Only a small part of the Vencord API is implemented.

### Change plugin settings

Go to **Plugins**, select an enabled plugin and choose **Settings**. The button becomes available when a running plugin exposes settings through Vencord’s `definePluginSettings` API. Click **On** or **Off** to change a switch. For text, numbers and menus, change one field and choose **Apply**. If the plugin requests a restart, choose **Back to plugins → Reload**.

For example, enable **Hover Controls** in SpotifyControls to collapse the playback buttons until the pointer enters the player. Turn off **Previous Button Restarts Track** to let the plugin request the previous track even after three seconds. Whether the player accepts the request depends on the active media session.

Changes are saved by plugin ID in the portable profile. New imports use the host bundled with BetterPhoenix, so updating the app can improve compatibility without recompiling the plugin. If you imported a plugin with an older development build and its settings are unavailable, remove the installed copy and add the original source folder again. Keep the same plugin name to reuse its stored values.

You can also open the manager with a local folder from PowerShell. The path must be absolute.

```powershell
.\betterphoenix.exe --install-plugin "D:\Plugins\spotifyControls"
```

### Keyboard controls

In **Plugins**, select a running plugin. When its interactive panel is visible over Discord, choose **Focus controls**. Use **Tab** and **Shift+Tab** to move, **Enter** or **Space** to activate a button, and **Escape** to return to Discord. Use the arrow keys, **Home** and **End** on sliders. The **Menu** key or **Shift+F10** opens a control’s menu if the plugin provides one.

Plugins can handle keys themselves. If you cannot see a control, check the plugin’s visibility settings. For example, turn off **Hover Controls** to keep the player buttons visible.

### Tooltips

Hover over the track, artist or album in SpotifyControls for about half a second. The player supplies the full names through its original `title` attributes. Leaving the label dismisses the tooltip. A plain title also works on elements created with `BdApi.DOM.createElement`.

For a custom hint, pass a plugin-owned element to `BdApi.UI.createTooltip`. This example assumes `button` is already in the plugin panel.

```js
const tip = BdApi.UI.createTooltip(button, "Resume playback", { side: "bottom" });
tip.disabled = true;  // Suppress automatic display on entry.
tip.show();          // Manual display still works.
setTimeout(() => tip.hide(), 1500);
```

The [BetterDiscord tooltip API](https://github.com/BetterDiscord/BetterDiscord/blob/8ee45aefd439a83264c0c1884bf4c55a88ee0375/src/betterdiscord/ui/tooltip.ts) also works through `new BdApi(name).UI` for these cases. Use `top`, `right`, `bottom` or `left` for `side`. The native window can flip to fit the screen unless `preventFlip` is set. Supported styles are `primary`, `info`, `success`, `warn` and `danger`. Only one text hint is shown per panel. Text is capped at 1,024 UTF-16 code units and long labels can be clipped. HTML labels, custom tooltip markup, popup tooltips and arbitrary Discord elements remain unsupported.

### Context menus

Right-click an interactive element that the plugin owns. Use the arrow keys and Enter to select an action, or press Escape to dismiss the popup. Volume controls accept clicks, drags and arrow keys. Closing the plugin or hiding the client retires the popup.

In SpotifyControls, right-click the cover for **Open Album**, **View Album Cover** and **Volume**. The viewer uses the local artwork thumbnail. The volume request needs a supported Windows mixer session. The original plugin only attaches its song and artist menus when it receives IDs. The Windows media source currently supplies names without those IDs. Album links can also be incomplete. The **Use Spotify URIs** preference changes the original plugin’s link format when a link is available.

Install only trusted plugins. During a panel click or menu selection, a plugin can write text to the clipboard or request that Windows open an HTTPS or Spotify link. The bridge does not read the clipboard.

## Try a single file

1. Save [WelcomeBack.plugin.js](../examples/WelcomeBack.plugin.js) with its full filename.
2. Open **Plugins → Add plugin...** and select it, or drop the file on the manager. Installation copies the file into **Open folder** and leaves it off.
3. Search for **WelcomeBack** and choose **Enable**. Look for the start count at the bottom of the manager. A connected, visible Phoenix window also gets a short greeting.
4. Choose **Reload**. The count should increase. Choose **Disable** to stop it. Choose **Remove** to stop the script and move the installed copy to a backup. Saved settings stay in your profile.
5. **Undo remove** restores the last script removed in this session, with its switch off. If the filename is taken, the manager leaves the existing file alone. For an older removal, use **Add plugin...** and select the backup under `data/.local/removed-plugins/`. Each removal keeps a separate copy.

A single file needs a `/** ... */` metadata comment with `@name` in its first 8 KiB. Keep the name stable and unique. Include `@author` and `@version` for the list. Export an object or a class with `start()` and `stop()` using `module.exports`. See the example above for cleanup and a saved setting. Importing a file does not guarantee compatibility. The [native renderer](VENCORD_COMPAT.md#betterdiscord-rendering) supports a subset of React, ReactDOM and plugin-owned elements. Node.js, Discord’s internal modules, arbitrary Webpack patches, general network access and compilation of BetterDiscord TypeScript files remain unavailable.

To try an unchanged BetterDiscord plugin, disable the other Oneko copies first. Choose **Plugins → Add plugin...**, select [oneko.plugin.js](../tests/fixtures/oneko-betterdiscord/oneko.plugin.js), then select **OnekoPlugin → Enable**. This version uses a cached script and GIF. Choose **Disable** to remove the cat.

## Try a folder

1. Extract the plugin if it arrived in a ZIP. Pick the individual folder that contains `plugin.json` or `manifest.json`. For a working example, try [Click counter](../examples/click-counter/) or [Local clock](../examples/local-clock/).
2. Drop that folder onto BetterPhoenix. You can also choose **Plugins → Add plugin...** and select the manifest. The app checks the entry syntax, copies the package to **Open folder** and leaves it disabled.
3. Select **Enable** when you trust the plugin. For Click counter, connect Phoenix and click the button to increase the count. Select **Reload** to reread the installed files. The count persists.
4. **Remove** stops the worker and moves the installed folder to `data/.local/removed-plugins/`. **Undo remove** moves it back intact with its switch off. A replacement at the original path prevents restoration and leaves the backup alone. You can also add an archived folder manually after reopening the manager.

The source you selected stays untouched. Editing the source outside BetterPhoenix has no effect on an installed copy. To replace an installed version, remove it and add the revised folder. Keep the plugin ID stable to retain settings.

`Running` means the script started. Local clock and Oneko draw click-through layers over the visible client. They cannot add interactive Discord controls. Multiple text panels can overlap. If a package interferes with startup, close the manager and move that package out of the plugins folder.

## Create your own folder package

Copy the [manifest](../examples/local-clock/plugin.json). Give the folder and `id` a new, unique lowercase name using letters, numbers and hyphens. Set a display name and version. Keep `runtime` set to `js`, `api` at 1 and `capabilities` at 4 for this visual example.

The entry script exports an object with `start()` and `stop()`. Both methods receive that object as `this`. Create UI in start, retain references to it and your timer IDs, then remove the UI and clear your timers in stop. Use [the modular example](../examples/click-counter/src/index.cjs) to split a plugin across files.

### Local modules

A `plugin.json` package declares its own relative JavaScript entry. A `manifest.json` package uses `name` for its ID and `index.js` for its entry. Built-in Oneko and native DLLs have separate loading paths. To import a Vencord TypeScript source tree that also has a manifest, select its `index.ts` or `index.tsx` directly.

- Use `require("./lib")` for local JavaScript and `require("../labels.json")` for data. The resolver tries exact paths, then `.js`, `.cjs`, `.json` and directory index files. Write paths with forward slashes and matching case. A CSS import with an explicit `.css` extension returns text for `BdApi.DOM.addStyle`.
- A worker loads a private snapshot on activation. Repeated requests for a module share its exports. Circular dependencies can see partial exports. The host resolves dependencies when the plugin requests them, so a missing dependency can fail on enable or later.
- The importer accepts up to 256 entries including folders, 12 levels of nesting, 8 MiB per file, 16 MiB total and a 64 KiB manifest. It copies JavaScript, JSON, CSS, common images, documentation, licenses and source maps. Dot-prefixed paths and `node_modules` are skipped. Linked files and unsupported file types can prevent import.
- Use a built CommonJS package. Node.js system modules, npm dependency installation, external paths and remote module downloads are unavailable. Installing a folder runs no package scripts. Native DLLs require manual installation and have the full privileges of the manager.

| API | Current behavior |
| --- | --- |
| `document.createElement`, `document.body` | A small native tree with append, insert and remove. It cannot query Discord's UI. |
| `textContent`, `style.background`, `style.height` | Text rows rendered into a 320-pixel-wide surface. The current painter stacks rows vertically. |
| `setInterval`, `setTimeout` and their clear functions | A shared 100 ms tick per plugin. Hosted ticks pause when the client is unavailable, minimized or hidden. |
| `requestAnimationFrame`, `cancelAnimationFrame` | One-shot callbacks on host ticks. Multiple callbacks can run in order, and each is cancellable. |
| `localStorage`, `window.localStorage` | Persistent strings with `getItem`, `setItem`, `removeItem`, `key`, `length` and `clear`. |
| `BdApi.Data` | Use `save(name, key, value)`, `load(name, key)` and `delete(name, key)` for JSON values. With `new BdApi(name).Data`, omit the name argument. |
| `BdApi.DataStore` | Legacy string access using `get`, `set` and `delete`. |
| `BdApi.Plugins.isEnabled(idOrFile)` | Check an enabled plugin by ID or an installed script by filename. Also available on `new BdApi(name).Plugins`. |
| `BdApi.UI.showToast(message)` | A short message in the manager footer. |
| [`BdApi.UI.createTooltip(node, text, options)`](#tooltips) | Display a text hint on hover or call `show()` and `hide()`. |
| [`BdApi.Patcher`](VENCORD_COMPAT.md#betterdiscord-method-patches) | Wrap JavaScript methods inside the current worker with `before`, `instead` and `after`. Supports individual removal, `getPatchesByCaller` and `unpatchAll`. |
| `BdApi.ContextMenu` | `buildItem`, `buildMenu`, `open` and `close` for plugin-owned elements. Supports text, groups, separators, toggles and radio items. Native Discord menu patching is unavailable. |

## Plugin events

Vencord plugins can declare a `flux` object or import `FluxDispatcher` from `@webpack/common`. BetterDiscord plugins can use `BdApi.Webpack.getByKeys("dispatch", "subscribe")`. Both expose the same dispatcher inside a worker. An event sent by one worker stays there. The host delivers native events separately to each eligible plugin.

The dispatcher supports `subscribe`, `unsubscribe`, `dispatch`, `wait` and `isDispatching`. It takes a snapshot of listeners for each event, runs them in registration order and queues nested dispatches. A handler added during a callback starts receiving subsequent events. Removing a handler leaves the current snapshot intact. The host logs synchronous errors and rejected handler promises and clears subscriptions on shutdown. A worker can register up to 4,096 subscriptions and process up to 1,024 actions and deferred callbacks per dispatch chain.

The native event source currently supplies `SPOTIFY_PLAYER_STATE` from the Windows media provider. Channel, account, stream, message and voice events still need their own native providers. A plugin can register those names, but registering a handler alone cannot make those events arrive.

- The [Vencord example](../tests/fixtures/flux/vencord/index.ts) declares a player-state handler. New imports requesting only that event receive read access. The importer identifies control requests through a literal `vcSpotifyMarker` lookup using `findByProps` or `findByPropsLazy`. Reimport older sources to refresh their access labels.
- The [BetterDiscord example](../tests/fixtures/flux/betterdiscord/index.js) uses a [JavaScript folder manifest](../tests/fixtures/flux/betterdiscord/plugin.json) with `capabilities: 8` for read-only media access. A standalone `.plugin.js` can dispatch local events and has no media permission.

## Linked plugins

Install each required plugin locally. Choose **Enable** on the plugin you want to use. If it needs other switches turned on, BetterPhoenix lists the plugins and flags media access. Choose **Yes** to start them together or **No** to leave everything as it was. When a plugin is missing, the manager shows the ID to install.

The manager starts shared requirements once, before the plugins that use them. If startup or saving fails, it stops the new workers and restores the previous switches. A plugin may already have saved some of its own data during startup. Turning off a shared requirement asks before stopping its consumers. Turning off a consumer leaves its requirements enabled. Disable dependent plugins before removing or reloading their shared requirement.

Vencord source imports read a literal `dependencies: ["Example"]` array on `definePlugin`. Reimport older sources to add the dependency list to their local metadata. A JavaScript folder can declare `"dependencies": ["Example"]` in `plugin.json`. Use exact plugin IDs, including case. An installed BetterDiscord script can satisfy a dependency through its `@name`.

Limits are 32 direct IDs, 64 levels and 128 plugins in one startup plan. Cycles, missing IDs and native DLL requirements stop activation. The manager does not download missing plugins or share JavaScript objects across workers. Plugins that need a specific Discord service still require its API to be available.

## Check whether another plugin is enabled

A BetterDiscord addon can call `BdApi.Plugins.isEnabled("Example")`. A Vencord addon can import `isPluginEnabled` from `@api/PluginManager` and call `isPluginEnabled("Example")`. Use the exact plugin ID. A single-file addon also accepts its installed filename, such as `Example.plugin.js`.

An exact ID takes precedence over a filename. The result follows the manager switch. A plugin can check during module initialization, even if the other worker is still starting. A running worker receives changes on its next update. Unknown and disabled IDs return `false`. The shared list holds up to 64 KiB of UTF-8 keys. This API supplies no other plugin’s code, settings or instance. The manager handles [linked plugins](#linked-plugins). The lookup API cannot start another plugin.

## Settings and recovery

Each plugin has its own storage keyed by ID. BetterDiscord files use `@name`. Vencord sources use the literal `name` in `definePlugin`. Data and activation switches live in `data/.local/plugins.sqlite3` beside the portable app. With `--workspace`, look in `.local` under that folder. Close BetterPhoenix before copying the profile. The manager ignores enable flags shipped in third-party `state.json` files. Enable previously installed third-party packages once after upgrading. Legacy DLL settings files need manual migration.

The script store allows 1,024 entries, 512 bytes per encoded key, 64 KiB per value and 1 MiB total per plugin. Changes are batched during execution and saved on normal shutdown. A crash can lose recent changes.

Each enabled JS plugin runs in its own QuickJS worker. The manager watches for worker exit or a stalled heartbeat and disables the affected plugin. Each worker has a 160 MiB process limit and a 64 MiB JS heap limit. Scripts are capped at 8 MiB, with 4,096 pending timers and 4,096 animation callbacks. The interpreter checks time limits of 500 ms for evaluation, 250 ms for each lifecycle call and 50 ms per tick. These limits help contain faults. Workers still run under your Windows account and native DLLs run inside the manager. See the [platform design](PLUGIN_PLATFORM.md) for remaining work.

## Verify changes

Run `npm run build:desktop` on Windows. The package test copies this example into a disposable workspace, checks its text and visibility, hides and restores the test window, and stops and restarts the package. See [real-client observations](IMPLEMENTATION_STATUS.md) for the extracted app.

After `npm run package:desktop`, open one native Phoenix client and leave it visible. Run `npm run package:check -- --live-plugins` to test automatic discovery from the verified ZIP. It enables bundled Oneko, checks the worker and sprite window, rescans, relaunches the manager with an unavailable selection, returns to automatic selection, restarts the manager and disables the plugin. The test uses temporary data and leaves Discord running. It checks bounds and click-through styles. It does not measure animation fidelity or change monitor scale.
