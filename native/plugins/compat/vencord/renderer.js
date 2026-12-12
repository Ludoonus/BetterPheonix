// SPDX-License-Identifier: Apache-2.0
import Reconciler from "react-reconciler";
import { DefaultEventPriority, DiscreteEventPriority } from "react-reconciler/constants";

let priority = 0;
const noOp = () => {};
const context = {};
const append = (parent, child) => {
    if (child.parentNode) child.parentNode.removeChild(child);
    parent.appendChild(child);
};
const insert = (parent, child, before) => {
    if (before === child) return;
    if (child.parentNode) child.parentNode.removeChild(child);
    parent.insertBefore(child, before);
};
const remove = (parent, child) => parent.removeChild(child);
function update(node, props) {
    const { children, ref, ...attributes } = props;
    node.props = attributes;
    if (attributes.onClick || attributes.onContextMenu) document.interactive = true;
    node.style = attributes.style || {};
    node.className = attributes.className || "";
    node.id = attributes.id || "";
    node.textContent = typeof children === "string" || typeof children === "number" ? String(children) : "";
}
const renderer = Reconciler({
    rendererPackageName: "betterphoenix", rendererVersion: "1",
    supportsMutation: true, supportsPersistence: false, supportsHydration: false,
    isPrimaryRenderer: true, getRootHostContext: () => context, getChildHostContext: () => context,
    getPublicInstance: node => node, prepareForCommit: () => null, resetAfterCommit: noOp,
    createInstance(type, props) {
        const node = document.createElement(type);
        update(node, props);
        return node;
    },
    createTextInstance(text) {
        const node = document.createElement("span");
        node.textContent = text;
        return node;
    },
    shouldSetTextContent: (_, props) => ["string", "number"].includes(typeof props.children),
    commitUpdate: (node, type, oldProps, props) => update(node, props),
    commitTextUpdate(node, oldText, text) { node.textContent = text; },
    resetTextContent(node) { node.textContent = ""; },
    appendInitialChild: append, appendChild: append, appendChildToContainer: append,
    insertBefore: insert, insertInContainerBefore: insert, removeChild: remove, removeChildFromContainer: remove,
    clearContainer(root) { while (root.childNodes.length) remove(root, root.childNodes[0]); },
    hideInstance(node) { node.hidden = true; }, unhideInstance(node) { node.hidden = false; },
    hideTextInstance(node) { node.hidden = true; }, unhideTextInstance(node) { node.hidden = false; },
    finalizeInitialChildren: () => false, preparePortalMount: noOp, detachDeletedInstance: noOp,
    getInstanceFromNode: () => null, shouldAttemptEagerTransition: () => false,
    scheduleTimeout: setTimeout, cancelTimeout: clearTimeout, noTimeout: -1,
    getCurrentUpdatePriority: () => priority, setCurrentUpdatePriority: n => { priority = n; },
    resolveUpdatePriority: () => priority || DefaultEventPriority,
    maySuspendCommit: () => false, maySuspendCommitOnUpdate: () => false,
    maySuspendCommitInSyncRender: () => false, preloadInstance: () => true,
    startSuspendingCommit: noOp, suspendInstance: noOp, waitForCommitToBeReady: () => null,
    getSuspendedCommitReason: () => null, requestPostPaintCallback: fn => setTimeout(fn, 0),
    resolveEventTimeStamp: () => Date.now(), resolveEventType: () => null,
    trackSchedulerEvent: noOp, resetFormInstance: noOp, NotPendingTransition: null
});

export function commit(fn) {
    const previous = priority;
    priority = DiscreteEventPriority;
    try {
        renderer.flushSyncFromReconciler(fn);
        renderer.flushPassiveEffects();
    } finally { priority = previous; }
}

export function createPortal(child, container, key = null) {
    return renderer.createPortal(child, container, null, key);
}

export function createRendererRoot(container) {
    let failure;
    const error = e => { failure = e; };
    const root = renderer.createContainer(container, 0, null, false, null, "", error, error, error, null);
    return function render(child) {
        failure = undefined;
        renderer.updateContainerSync(child, root, null, null);
        renderer.flushSyncWork();
        renderer.flushPassiveEffects();
        if (failure) throw failure;
    };
}

export function mount(element, parent = document.body) {
    const container = document.createElement("div");
    parent.appendChild(container);
    const render = createRendererRoot(container);
    const removeRoot = () => {
        try { render(null); }
        finally { if (container.parentNode) container.parentNode.removeChild(container); }
    };
    try { render(element); }
    catch (error) { removeRoot(); throw error; }
    return removeRoot;
}
