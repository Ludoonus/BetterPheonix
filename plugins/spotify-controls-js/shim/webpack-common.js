// @webpack/common shim: Flux store base, dispatcher over the host bus and the
// React/Discord module re-exports upstream plugins import from here.
import * as React from "react";
import { useState, useEffect } from "react";

const host = globalThis.VencordHost;

export { React };
export { useState, useEffect };

export function useStateFromStores(_stores, callback) {
    // Vencord semantics: re-render whenever any subscribed store emits.
    // The native runtime has no Flux subscriptions of its own, so the shim
    // wires a force-update to each store's emitChange path.
    const [, force] = useState(0);
    const subs = [];
    useEffect(() => {
        for (const store of _stores) {
            if (!store || typeof store._dispatcher !== "object") continue;
            const handler = {
                _events: {},
                _dispatcher: store._dispatcher,
                _onChange: () => force(n => n + 1),
                _forceUpdate: () => force(n => n + 1),
            };
            store._dispatcher.subscribe(handler);
            subs.push(handler);
            globalThis.__bpSubs = (globalThis.__bpSubs || 0) + 1;
        }
        force(n => n + 1); // pick up store state present before mount
        return () => {
            for (const h of subs) store_unsubscribe(h);
        };
    }, []);
    return callback();
}

function store_unsubscribe(handler) {
    handler._dispatcher._subs = handler._dispatcher._subs.filter(s => s !== handler);
}

export const ContextMenuApi = {
    openContextMenu(props) {
        host.openContextMenu(props);
    },
    closeContextMenu() {
        host.closeContextMenu();
    },
};

export function Menu(props) {
    if (!props.open) return null;
    return host.renderMenu(props);
}

// Minimal Discord Slider stand-in with the wrapped-component hook SeekBar uses.
export class Slider extends React.Component {
    static $$vencordGetWrappedComponent() {
        return Slider;
    }
    render() {
        return null;
    }
}

export const Flux = {
    Store: class Store {
        constructor(dispatcher, events) {
            this._dispatcher = dispatcher;
            this._events = events;
            dispatcher.subscribe(this);
        }
        emitChange() {
            if (this._dispatcher.onStoreChange) this._dispatcher.onStoreChange(this);
        }
    },
};

export const FluxDispatcher = {
    _subs: [],
    subscribe(store) {
        this._subs.push(store);
    },
    unsubscribe(store) {
        this._subs = this._subs.filter(s => s !== store);
    },
    dispatch(event) {
        for (const store of this._subs) {
            const handler = store._events[event.eventType];
            if (handler) handler(event);
            // React force-update subscriptions (useStateFromStores shim)
            // carry no _events; notify them directly.
            if (store._forceUpdate) store._forceUpdate();
        }
    },
    onStoreChange(store) {
        if (store._onChange) store._onChange();
    },
    emitPlayerState(playerState) {
        host && this.dispatch({ eventType: "SPOTIFY_PLAYER_STATE", ...playerState });
    },
    emitDevices(devices) {
        this.dispatch({ eventType: "SPOTIFY_SET_DEVICES", devices });
    },
};
// Native -> plugin data bridge: the shared runtime publishes the live Spotify
// window title on globalThis.BpSpotifyTitle and calls BpSpotifyPoll every ~1s
// when it exists. Parse "Artist - Track" and feed the ORIGINAL store through
// its own FluxDispatcher path -- no store reimplementation.
globalThis.BpSpotifyPoll = () => {
    const title = globalThis.BpSpotifyTitle;
    if (!title) return;
    const idx = title.indexOf(" - ");
    const artists = idx > 0 ? title.slice(0, idx) : "Unknown Artist";
    const name = idx > 0 ? title.slice(idx + 3) : title;
    FluxDispatcher.emitPlayerState({
        track: {
            id: title,
            name,
            duration: 0,
            isLocal: false,
            album: { id: "", name: "", image: { height: 0, width: 0, url: "" } },
            artists: [{ id: "", href: "", name: artists, type: "artist", uri: "" }],
        },
        device: { id: "bp-native", is_active: true },
        isPlaying: true,
        volumePercent: 0,
        position: 0,
        actual_repeat: "off",
        shuffle: false,
    });
};
