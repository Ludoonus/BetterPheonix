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

// The Discord component exposes these parts to plugin styles. The range
// input owns the hit area, including the unfilled part of the track.
const sliderCss = [
    ".bp-slider{position:relative;--bar-offset:0px;}",
    ".bp-bar,.bp-barFill,.bp-grabber{position:absolute;pointer-events:none;}",
    ".bp-bar,.bp-barFill{top:10px;height:4px;border-radius:2px;}",
    ".bp-bar{background-color:#ffffff33;}",
    ".bp-barFill,.bp-grabber{background-color:var(--interactive-icon-active);}",
    ".bp-grabber{top:12px;margin-top:-7px;width:10px;height:14px;border-radius:4px;transform:translateX(-50%);}"
].join("\n");

export class Slider extends React.Component {
    static $$vencordGetWrappedComponent() { return Slider; }
    static getDerivedStateFromProps(props, state) { return { value: state.value ?? props.initialValue }; }
    state = {};
    componentDidMount() { globalThis.VencordHost.enableStyle(sliderCss); }
    render() {
        const { minValue = 0, maxValue = 100, onValueChange, asValueChanges, onValueRender,
            disabled, className, step = 1, "aria-label": label } = this.props;
        const value = this.state.value ?? minValue;
        const progress = Math.max(0, Math.min(1, (value - minValue) / (maxValue - minValue || 1))) * 100 + "%";
        const h = React.createElement;
        return h("div", { className: ["bp-slider", className].filter(Boolean).join(" ") },
            h("div", { className: "bp-bar" }),
            h("div", { className: "bp-barFill", style: { width: progress } }),
            h("div", { className: "bp-grabber", style: { left: progress } }),
            h("input", { type: "range", min: minValue, max: maxValue, value, step, disabled,
                style: { appearance: "none" }, "aria-label": label, "aria-valuetext": onValueRender?.(value),
                onChange: event => {
                    const next = event.currentTarget.valueAsNumber;
                    this.setState({ value: next });
                    if (event.type === "input") asValueChanges?.(next);
                    else onValueChange?.(next);
                }
            }));
    }
}
export const ContextMenuApi = {
    openContextMenu(...args) { globalThis.VencordHost.openContextMenu(...args); },
    closeContextMenu() { globalThis.VencordHost.closeContextMenu(); }
};
export { components as Menu } from "./menu";
