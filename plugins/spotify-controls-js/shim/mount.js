// Page-side host for unmodified Vencord plugins inside the shared JS runtime
// (native client window; no browser surface). Single bundle with the plugin
// so React, ReactDOM and the plugin share one module instance; provides the
// VencordHost global and mounts the plugin.
import plugin from "../upstream/index.tsx";
import { createRoot } from "react-dom/client";
import { flushSync } from "react-dom";

const styleTags = new Map();

function applyStyle(css, enabled) {
    let tag = styleTags.get(css);
    if (!tag) {
        tag = document.createElement("style");
        document.head.appendChild(tag);
        styleTags.set(css, tag);
    }
    tag.textContent = enabled ? css : "";
}

const registry = [
    {
        props: ["getActiveSocketAndDevice"],
        module: {
            getActiveSocketAndDevice() {
                // Discord's Spotify socket is not present in the native client;
                // report no active device so commands are inert until a provider
                // (SC-D authorization) supplies one.
                return { socket: { accountId: null, accessToken: null } };
            },
        },
    },
    {
        props: ["vcSpotifyMarker"],
        module: {
            vcSpotifyMarker: 1,
            get: spotifyFetch("get"),
            post: spotifyFetch("post"),
            put: spotifyFetch("put"),
        },
    },
];

function spotifyFetch(method) {
    return function (accountId, accessToken, options) {
        if (!accessToken) return Promise.resolve({ ok: false, status: 401 });
        return fetch("https://api.spotify.com/v1/me/player" + options.url.slice("/v1/me/player".length), {
            method,
            headers: { Authorization: "Bearer " + accessToken },
        });
    };
}

globalThis.VencordHost = {
    findByProps(...props) {
        for (const entry of registry) {
            if (props.every(p => p in entry.module)) return entry.module;
        }
        return null;
    },
    findByPropsLazy(...props) {
        return this.findByProps(...props);
    },
    isPluginEnabled() {
        return false;
    },
    enableStyle(css) {
        applyStyle(css, true);
    },
    disableStyle(css) {
        applyStyle(css, false);
    },
    copyWithToast(text) {
        if (navigator.clipboard) navigator.clipboard.writeText(text);
    },
    openImageModal() {},
    openContextMenu() {},
    closeContextMenu() {},
    renderMenu() {
        return null;
    },
};

let root = null;
globalThis.BpMount = () => {
    try {
        if (globalThis.window && window.addEventListener) {
            window.addEventListener("error", (e) => console.log("bp: window error " + (e && e.message)));
        }
        const host = document.createElement("div");
        host.id = "bp-vencord-plugin-host";
        document.body.appendChild(host);
        console.log("bp: createRoot typeof=" + typeof createRoot);
        root = createRoot(host, {
            onError: (e) => console.log("bp: react error " + e.message + " | " + (e.stack || "").split("\n").slice(0, 4).join(" / ")),
            onRecoverableError: (e) => console.log("bp: react recoverable " + e.message),
        });
        const probeEl = document.createElement("div");
        probeEl.id = "bp-probe";
        probeEl.textContent = "react-probe";
        host.appendChild(probeEl);
        try {
            flushSync(() => {
                root.render(
                    // VencordOriginal is absent in the native client; the wrapper renders
                    // the player above the (empty) original panel slot, same as upstream.
                    plugin.PanelWrapper ? plugin.PanelWrapper({ VencordOriginal: () => null }) : null,
                );
            });
        } catch (e) {
            console.log("bp: flushSync error " + e.message + " | " + (e.stack || "").split("\n").slice(0, 5).join(" / "));
        }
        try { globalThis.__bpStore = plugin.stores.SpotifyStore; } catch (e) { globalThis.__bpStore = null; }
        console.log("bp: render called, root=" + typeof root);
        console.log("bp: mounted");
        if (typeof plugin.start === "function") plugin.start();
    } catch (e) {
        console.log("bp: mount error " + e.message + " | " + (e.stack || "").split("\n").slice(0, 3).join(" / "));
    }
};

// The bundle is evaluated by the shared runtime, which has no module.exports
// lifecycle for IIFE bundles; mount immediately after host setup.
globalThis.BpMount();