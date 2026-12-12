// SPDX-License-Identifier: Apache-2.0
import { useSyncExternalStore } from "react";
import { OptionType as T } from "./utils-types";

const storageKey = "vencord.settings.v1";
const kinds = new Map([[T.BOOLEAN, "toggle"], [T.STRING, "text"], [T.NUMBER, "number"],
    [T.BIGINT, "bigint"], [T.SELECT, "select"], [T.SLIDER, "number"]]);

function initial(d) {
    return d.type === T.SELECT ? d.options.find(o => o.default)?.value : d.default;
}

function validType(d, value) {
    switch (d.type) {
        case T.STRING: return typeof value === "string";
        case T.BOOLEAN: return typeof value === "boolean";
        case T.SELECT: return d.options.some(o => Object.is(o.value, value));
        case T.BIGINT: if (typeof value !== "bigint") return false; break;
        case T.NUMBER: if (!Number.isFinite(value)) return false; break;
        case T.SLIDER:
            return Number.isFinite(value) && value >= Math.min(...d.markers) && value <= Math.max(...d.markers)
                && (!d.stickToMarkers || d.markers.includes(value));
        default: return true;
    }
    return !(value < d.min || value > d.max);
}

function decode(d, input) {
    if (typeof input !== "string") return;
    switch (d.type) {
        case T.BOOLEAN: return input === "true" ? true : input === "false" ? false : undefined;
        case T.STRING: return input;
        case T.SELECT: return /^\d+$/.test(input) ? d.options[Number(input)]?.value : undefined;
        case T.BIGINT: return /^-?\d+$/.test(input) ? BigInt(input) : undefined;
        case T.NUMBER: case T.SLIDER: return input.trim() ? Number(input) : undefined;
    }
}

export function definePluginSettings(def, checks = {}) {
    const data = Object.create(null);
    const listeners = new Set();
    const revisions = new Map();
    let version = 0;
    let saved = {};
    try { saved = JSON.parse(localStorage.getItem(storageKey)) || {}; } catch {}
    for (const [key, d] of Object.entries(def)) {
        if (Object.hasOwn(checks, key)) Object.assign(d, checks[key]);
        let value = Object.hasOwn(saved, key) ? saved[key] : undefined;
        if (d.type === T.BIGINT && typeof value === "string" && /^-?\d+$/.test(value)) value = BigInt(value);
        data[key] = value !== undefined && validType(d, value) ? value : initial(d);
    }
    for (const [key, value] of Object.entries(saved)) if (!Object.hasOwn(def, key)) data[key] = value;

    const subscribe = fn => { listeners.add(fn); return () => listeners.delete(fn); };
    function persist() {
        localStorage.setItem(storageKey, JSON.stringify(data, (_, v) => typeof v === "bigint" ? String(v) : v));
    }
    const store = new Proxy(data, {
        set(_, key, value) {
            const old = data[key];
            if (Object.is(old, value)) return true;
            data[key] = value;
            try {
                persist();
                if (Object.hasOwn(def, key)) def[key].onChange?.call(settings, value);
            } catch (error) {
                data[key] = old;
                persist();
                throw error;
            }
            revisions.set(key, ++version);
            for (const listener of listeners) listener();
            return true;
        }
    });
    const settings = {
        store, plain: data, def, descriptors: def, pluginName: "",
        withPrivateSettings() { return this; },
        set(key, value) { store[key] = value; },
        use(keys) {
            useSyncExternalStore(subscribe, () => keys
                ? keys.map(k => revisions.get(k.split(".")[0]) || 0).join(",") : version);
            return store;
        }
    };
    return settings;
}

// Only the worker sees plugin functions. The manager exchanges strings and
// selected indices. It never evaluates source or infers behavior from a key.
export function editor(settings, commit) {
    if (!settings?.def || !Object.keys(settings.def).length) return;
    const flag = value => Boolean(typeof value === "function" ? value.call(settings) : value);
    const visible = d => d.target !== "WEB" && !flag(d.hidden) && d.type !== T.CUSTOM;
    return request => {
        const { def, store } = settings;
        let error = "", restart = false;
        if (request) {
            try {
                const { key, input } = JSON.parse(request);
                const d = Object.hasOwn(def, key) && def[key];
                if (!d || !visible(d) || flag(d.disabled) || !kinds.has(d.type))
                    throw Error("This setting is unavailable.");
                const value = decode(d, input);
                if (value === undefined || !validType(d, value)) throw Error("Choose a valid value.");
                const accepted = d.isValid ? d.isValid.call(settings, value) : true;
                if (accepted !== true) throw Error(typeof accepted === "string" ? accepted : "Invalid value.");
                commit(() => { store[key] = value; });
                restart = !!d.restartNeeded;
            } catch (e) { error = String(e.message || e).slice(0, 240); }
        }
        const rows = [];
        for (const [key, d] of Object.entries(def)) {
            if (!visible(d)) continue;
            const description = d.description || "";
            const acronyms = description.match(/\b[A-Z]{2,}s?\b/g) || [];
            const title = d.displayName || key.replace(/([a-z\d])([A-Z])/g, "$1 $2")
                .replace(/[_-]+/g, " ").replace(/^./, s => s.toUpperCase())
                .replace(/\b[A-Za-z]+\b/g, word =>
                    acronyms.find(term => term.toLowerCase() === word.toLowerCase()) || word);
            const select = d.type === T.SELECT;
            const value = select ? d.options.findIndex(o => Object.is(o.value, store[key])) : store[key];
            rows.push({ key, title, description, kind: kinds.get(d.type) || "unsupported",
                disabled: flag(d.disabled), value: String(value ?? ""),
                choices: select ? d.options.map(o => o.label) : [] });
        }
        return JSON.stringify({ rows, error, restart });
    };
}
