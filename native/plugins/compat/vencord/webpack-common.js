// SPDX-License-Identifier: Apache-2.0
import * as React from "react";
export { React };
export const { useEffect, useState } = React;
export const FluxDispatcher = {
    listeners: new Map(),
    subscribe(type, fn) {
        if (!this.listeners.has(type)) this.listeners.set(type, new Set());
        this.listeners.get(type).add(fn);
    },
    unsubscribe(type, fn) { this.listeners.get(type)?.delete(fn); },
    dispatch(event) {
        const listeners = this.listeners.get(event.type ?? event.eventType);
        if (listeners) for (const fn of [...listeners]) fn(event);
    }
};

export const Flux = {
    Store: class {
        listeners = new Set();
        constructor(dispatcher, handlers) {
            for (const [type, handler] of Object.entries(handlers))
                dispatcher.subscribe(type, handler.bind(this));
        }
        addChangeListener(fn) { this.listeners.add(fn); }
        removeChangeListener(fn) { this.listeners.delete(fn); }
        emitChange() { for (const fn of [...this.listeners]) fn(); }
    }
};

export function useStateFromStores(stores, read, dependencies, equal = Object.is) {
    const current = React.useRef();
    const [, redraw] = React.useReducer(x => x + 1, 0);
    current.current = { read, equal, value: read() };
    React.useLayoutEffect(() => {
        function update() {
            const { read, equal, value } = current.current;
            if (!equal(value, read())) redraw();
        }
        for (const store of stores) store.addChangeListener(update);
        update();
        return () => { for (const store of stores) store.removeChangeListener(update); };
    }, stores);
    return current.current.value;
}

export class Slider extends React.Component {
    static $$vencordGetWrappedComponent() { return Slider; }
    static getDerivedStateFromProps(props, state) { return { value: state.value ?? props.initialValue }; }
    state = {};
    render() {
        const { minValue, maxValue, onValueChange, asValueChanges, onValueRender } = this.props;
        return React.createElement("input", { type: "range", value: this.state.value,
            min: minValue, max: maxValue, onChange: onValueChange, onInput: asValueChanges,
            "aria-valuetext": onValueRender?.(this.state.value) });
    }
}
export const ContextMenuApi = {
    openContextMenu(...args) { globalThis.VencordHost.openContextMenu(...args); },
    closeContextMenu() { globalThis.VencordHost.closeContextMenu(); }
};
export function Menu() { throw new Error("The native context menu API is unavailable"); }
