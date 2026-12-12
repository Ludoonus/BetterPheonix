// SPDX-License-Identifier: Apache-2.0
import "./bootstrap";
import { installMenus } from "./menu";
import { editor } from "./api-Settings";
import { React, FluxDispatcher } from "@webpack/common";
import { commit, mount } from "./renderer";
import plugin from "betterphoenix:entry";

const host = globalThis.VencordHost;
installMenus(host);
const slots = new Map([["PanelWrapper", "accountPanel"]]);
const disposers = [];
const originalSlot = () => null;
host.name = plugin.name;
if (plugin.settings) plugin.settings.pluginName = plugin.name;
host.patches = plugin.patches || [];
host.dispatch = event => commit(() => FluxDispatcher.dispatch(event));
host.event = (node, prop, value) => {
    if (typeof node?.props?.[prop] !== "function") return false;
    try { commit(() => node.props[prop](value)); }
    finally { host.flushMenu(); }
    return true;
};
globalThis.module.exports = {
    editSettings: editor(plugin.settings, commit),
    start() {
        if (plugin.patches?.length && !plugin.start && ![...slots.keys()].some(name => plugin[name]))
            throw new Error("No supported native mount for the requested webpack patches");
        if (globalThis.BetterPhoenixMedia) {
            const media = globalThis.BetterPhoenixMedia;
            media.onChange = state => host.dispatch({
                type: "SPOTIFY_PLAYER_STATE",
                track: state.active ? {
                    id: "", name: state.title, duration: state.duration, isLocal: true,
                    artists: state.artist ? [{ name: state.artist, id: "" }] : [],
                    album: { id: "", name: state.album, image: state.cover ?
                        { url: "betterphoenix:media/cover", width: 80, height: 80 } : null }
                } : null,
                device: state.active ? { is_active: true } : null,
                position: state.position, isPlaying: state.playing, shuffle: state.shuffle,
                volumePercent: state.volume, actual_repeat: state.repeat
            });
            disposers.push(() => { delete media.onChange; });
        }
        plugin.start?.();
        for (const [name, slot] of slots) {
            if (!plugin[name]) continue;
            const dispose = mount(React.createElement(plugin[name], { VencordOriginal: originalSlot }));
            disposers.push(dispose);
            document.body.childNodes.at(-1).slot = slot;
        }
    },
    stop() {
        try {
            host.clearMenus();
            for (const dispose of disposers.splice(0).reverse()) dispose();
            plugin.stop?.();
        } finally {
            host.clearStyles();
            FluxDispatcher.listeners.clear();
        }
    }
};
