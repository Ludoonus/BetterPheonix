// Page-side host for unmodified Vencord plugins inside the shared JS runtime
// (native client window; no browser surface). Single bundle with the plugin
// so React, ReactDOM and the plugin share one module instance; provides the
// VencordHost global and mounts the plugin.
import plugin from "../upstream/index.tsx";
import { createRoot } from "react-dom/client";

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
    const host = document.createElement("div");
    host.id = "bp-vencord-plugin-host";
    document.body.appendChild(host);
    root = createRoot(host);
    root.render(
        // VencordOriginal is absent in the native client; the wrapper renders
        // the player above the (empty) original panel slot, same as upstream.
        plugin.PanelWrapper ? plugin.PanelWrapper({ VencordOriginal: () => null }) : null,
    );
    if (typeof plugin.start === "function") plugin.start();
};

// The bundle is evaluated by the shared runtime, which has no module.exports
// lifecycle for IIFE bundles; mount immediately after host setup.
globalThis.BpMount();