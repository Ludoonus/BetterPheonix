// SPDX-License-Identifier: Apache-2.0
import "./bootstrap";
import { installMenus } from "./menu";
import { editor } from "./api-Settings";
import { React, FluxDispatcher } from "@webpack/common";
import { commit, mount } from "./renderer";
import plugin from "betterphoenix:entry";

const host = globalThis.VencordHost;
installMenus(host);
// A native surface takes the place of a known Discord component. Resolve
// the wrapper and original-component prop from the plugin's declaration.
const surfaces = new Map([
    ["#{intl::USER_PROFILE_ACCOUNT_POPOUT_BUTTON_A11Y_LABEL}", "accountPanel"]
]);
function declaredMounts(plugin) {
    const mounts = new Map();
    for (const patch of plugin.patches ?? []) {
        const slot = surfaces.get(patch.find);
        if (!slot || patch.predicate?.() === false) continue;
        for (const replacement of [patch.replacement].flat()) {
            if (typeof replacement?.replace !== "string" || replacement.predicate?.() === false) continue;
            const wrapper = /^\$self\.([$\w]+)\s*,\s*\{\s*([$\w]+)\s*:\s*\$1\s*,\s*$/.exec(replacement.replace);
            if (!wrapper || !(replacement.match instanceof RegExp))
                throw Error("Unsupported component wrapper for " + slot);
            const [, method, prop] = wrapper;
            if (!Object.hasOwn(plugin, method) || typeof plugin[method] !== "function" || mounts.has(slot))
                throw Error("Missing or ambiguous component for " + slot);
            mounts.set(slot, { component: plugin[method], prop });
        }
    }
    return mounts;
}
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
        for (const id of plugin.dependencies ?? []) {
            if (!host.isPluginEnabled(id))
                throw Error("Enable " + id + " first or import this plugin again to resolve dependencies.");
        }
        const mounts = declaredMounts(plugin);
        if (plugin.patches?.length && !plugin.start && !mounts.size)
            throw new Error("No supported native mount for the requested webpack patches");
        const handlers = Object.entries(plugin.flux ?? {});
        for (const [type, handler] of handlers)
            if (!type || typeof handler !== "function") throw TypeError("Invalid Flux handler for " + type);
        plugin.start?.();
        for (const [type, handler] of handlers) {
            const listener = handler.bind(plugin);
            FluxDispatcher.subscribe(type, listener);
            disposers.push(() => FluxDispatcher.unsubscribe(type, listener));
        }
        for (const [slot, { component, prop }] of mounts) {
            const dispose = mount(React.createElement(component, { [prop]: originalSlot }));
            disposers.push(dispose);
            document.body.childNodes.at(-1).slot = slot;
        }
    },
    stop() {
        try {
            host.clearMenus();
            plugin.stop?.();
        } finally {
            try { for (const dispose of disposers.splice(0).reverse()) dispose(); }
            finally { host.clearStyles(); }
        }
    }
};
