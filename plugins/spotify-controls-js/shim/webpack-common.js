// @webpack/common shim: Flux store base, dispatcher over the host bus and the
// React/Discord module re-exports upstream plugins import from here.
import * as React from "react";
import { useState, useEffect } from "react";

const host = globalThis.VencordHost;

export { React };
export { useState, useEffect };

export function useStateFromStores(_stores, callback) {
    return useState(callback());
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