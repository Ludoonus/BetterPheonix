// SPDX-License-Identifier: Apache-2.0
// Loaded on first access to React, in the same worker as the original plugin.
import * as React from "react";
import { createRendererRoot, createPortal, commit } from "./renderer";

const roots = new Map();

function checkContainer(node) {
    if (!node || node.nodeType !== 1 || node.ownerDocument !== document)
        throw TypeError("Expected a plugin-owned element");
}

function createRoot(node) {
    checkContainer(node);
    if (roots.has(node)) throw Error("This element already has a root");
    document.interactive = true;
    const render = createRendererRoot(node);
    const root = {
        render(element) {
            if (roots.get(node) !== root) throw Error("Cannot update an unmounted root");
            render(element);
        },
        unmount() {
            if (roots.get(node) !== root) return;
            roots.delete(node);
            render(null);
        }
    };
    roots.set(node, root);
    return root;
}

const ReactDOM = {
    createRoot,
    createPortal(child, container, key) {
        checkContainer(container);
        return createPortal(child, container, key);
    },
    flushSync(fn = () => {}) {
        let value;
        commit(() => { value = fn(); });
        return value;
    },
    render(child, container, callback) {
        (roots.get(container) || createRoot(container)).render(child);
        callback?.();
    },
    unmountComponentAtNode(container) {
        const root = roots.get(container);
        root?.unmount();
        return !!root;
    }
};

export function load() {
    document.commitEvent = (node, prop, value) => {
        commit(() => node.props[prop](value));
        return true;
    };
    return {
        React, ReactDOM,
        dispose() {
            let error;
            for (const root of [...roots.values()]) {
                try { root.unmount(); }
                catch (e) { error ??= e; }
            }
            if (error) throw error;
        }
    };
}
