// SPDX-License-Identifier: Apache-2.0
// Initialize before importing any plugin modules. The registry exposes local
// capabilities only. No network, Discord account or Spotify token is needed.
const styles = new Map();
const unavailable = feature => () => { throw new Error(feature + " is unavailable in this build"); };
function mediaRequest(_account, _unused, { url, query = {} }) {
    const prefix = "https://api.spotify.com/v1/me/player/";
    if (!url.startsWith(prefix)) throw new Error("Unsupported player route");
    const route = url.slice(prefix.length);
    const value = route === "volume" ? query.volume_percent : route === "seek" ? query.position_ms :
        route === "shuffle" ? Number(query.state) :
        route === "repeat" ? ["off", "context", "track"].indexOf(query.state) : 0;
    if (!globalThis.BetterPhoenixMedia?.request?.(route, value))
        return Promise.reject(new Error("The selected player does not support " + route));
    return Promise.resolve({ ok: true, status: 202 });
}
globalThis.VencordNative = {
    native: {
        openExternal(url) {
            const opened = globalThis.BetterPhoenixUI.open(String(url));
            if (!opened) BdApi.UI.showToast("This link is unavailable.");
            return opened;
        }
    }
};
const modules = [
    globalThis.BdApi.Webpack.getByKeys("dispatch", "subscribe"),
    { getActiveSocketAndDevice: () => ({ socket: {} }) },
    { vcSpotifyMarker: true, get: unavailable("Player requests"), post: mediaRequest, put: mediaRequest }
];
globalThis.VencordHost = {
    findByProps(...props) {
        const resolved = modules.find(entry => props.every(key => key in entry));
        if (!resolved) throw new Error("Missing host module for " + props.join(", "));
        return resolved;
    },
    findByPropsLazy(...props) { return this.findByProps(...props); },
    isPluginEnabled: name => globalThis.BdApi.Plugins.isEnabled(name),
    enableStyle(css) {
        if (styles.has(css)) return;
        const tag = document.createElement("style");
        tag.textContent = css;
        document.head.appendChild(tag);
        styles.set(css, tag);
    },
    disableStyle(css) {
        const tag = styles.get(css);
        if (tag) { document.head.removeChild(tag); styles.delete(css); }
    },
    clearStyles() { for (const css of styles.keys()) this.disableStyle(css); },
    copyWithToast(text, message = "Copied to clipboard") {
        if (!globalThis.BetterPhoenixUI.copy(String(text))) throw Error("Could not copy text");
        BdApi.UI.showToast(message);
    }
};
