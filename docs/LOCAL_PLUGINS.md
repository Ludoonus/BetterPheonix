# Install or write a local plugin

Use the [Windows source build](GETTING_STARTED.md) for these steps. Install only plugins you trust. You can minimize BetterPhoenix while using plugins. Closing the manager stops them.

## Install a Vencord plugin

Use the Windows build from this checkout. A previous release may only offer the BetterDiscord file picker.

1. Keep the plugin's source folder together, including its local imports and stylesheets. If you downloaded a repository ZIP, extract it first.
2. Drop the individual plugin folder onto BetterPhoenix, or choose **Plugins → Add plugin...** and select its **index.ts** or **index.tsx**. JavaScript and JSX entry points are accepted too.
3. Check the plugin name and access label. **Media controls** means the script can read Windows playback information and send supported playback commands. Choose **Enable** only if you trust the source.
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

Open **Plugins → Open folder**. Copy [local-clock](../examples/local-clock/) there with `plugin.json` and `index.js` directly inside `local-clock/`. Switch pages and return to **Plugins**, search for **Local clock** and choose **Enable**. Edit the installed copy and use **Reload** to test changes. To uninstall a folder package, disable it and move its folder out of **Open folder**. The **Remove** button applies only to single files.

`Running` means the script started. Local clock and Oneko draw click-through layers over the visible client. They cannot add interactive Discord controls. Multiple text panels can overlap. If a package interferes with startup, close the manager and move that package out of the plugins folder.

## Create your own folder package

Copy the [manifest](../examples/local-clock/plugin.json). Give the folder and `id` a new, unique lowercase name using letters, numbers and hyphens. Set a display name and version. Keep `runtime` set to `js`, `api` at 1 and `capabilities` at 4 for this visual example.

The entry script exports an object with `start()` and `stop()`. Both methods receive that object as `this`. Create UI in start, retain references to it and your timer IDs, then remove the UI and clear your timers in stop. Use a self-contained script without external modules.

| API | Current behavior |
| --- | --- |
| `document.createElement`, `document.body` | A small native tree with append, insert and remove. It cannot query Discord's UI. |
| `textContent`, `style.background`, `style.height` | Text rows rendered into a 320-pixel-wide surface. The current painter stacks rows vertically. |
| `setInterval`, `setTimeout` and their clear functions | A shared 100 ms tick per plugin. Hosted ticks pause when the client is unavailable, minimized or hidden. |
| `requestAnimationFrame`, `cancelAnimationFrame` | One-shot callbacks on host ticks. Multiple callbacks can run in order, and each is cancellable. |
| `localStorage`, `window.localStorage` | Persistent strings with `getItem`, `setItem`, `removeItem`, `key`, `length` and `clear`. |
| `BdApi.Data` | Use `save(name, key, value)`, `load(name, key)` and `delete(name, key)` for JSON values. With `new BdApi(name).Data`, omit the name argument. |
| `BdApi.DataStore` | Legacy string access using `get`, `set` and `delete`. |
| `BdApi.UI.showToast(message)` | A short message in the manager footer. |
| `BdApi.ContextMenu` | `buildItem`, `buildMenu`, `open` and `close` for plugin-owned elements. Supports text, groups, separators, toggles and radio items. Native Discord menu patching is unavailable. |

## Settings and recovery

Each plugin has its own storage keyed by ID. BetterDiscord files use `@name`. Vencord sources use the literal `name` in `definePlugin`. Data and activation switches live in `data/.local/plugins.sqlite3` beside the portable app. With `--workspace`, look in `.local` under that folder. Close BetterPhoenix before copying the profile. The manager ignores enable flags shipped in third-party `state.json` files. Enable previously installed third-party packages once after upgrading. Legacy DLL settings files need manual migration.

The script store allows 1,024 entries, 512 bytes per encoded key, 64 KiB per value and 1 MiB total per plugin. Changes are batched during execution and saved on normal shutdown. A crash can lose recent changes.

Each enabled JS plugin runs in its own QuickJS worker. The manager watches for worker exit or a stalled heartbeat and disables the affected plugin. Each worker has a 160 MiB process limit and a 64 MiB JS heap limit. Scripts are capped at 8 MiB, with 4,096 pending timers and 4,096 animation callbacks. The interpreter checks time limits of 500 ms for evaluation, 250 ms for each lifecycle call and 50 ms per tick. These limits help contain faults. Workers still run under your Windows account and native DLLs run inside the manager. See the [platform design](PLUGIN_PLATFORM.md) for remaining work.

## Verify changes

Run `npm run build:desktop` on Windows. The package test copies this example into a disposable workspace, checks its text and visibility, hides and restores the test window, and stops and restarts the package. See [real-client observations](IMPLEMENTATION_STATUS.md) for the extracted app.
