// SPDX-License-Identifier: Apache-2.0
import * as React from "react";
import { mount } from "./renderer";

const host = () => globalThis.VencordHost;

function Menu({ navId, onClose, children, ...props }) {
    return <div id={navId} role="menu" aria-label={props["aria-label"]} onClose={onClose}
        className="bp-menu">{children}</div>;
}

function MenuItem({ id, label, icon, leadingAccessory, disabled, action, dontCloseOnAction,
    checked, subtext, color, children }) {
    const Icon = leadingAccessory?.icon || icon;
    const activate = event => {
        if (disabled) return;
        try { action?.(event); }
        finally { if (!dontCloseOnAction) host().closeContextMenu(); }
    };
    return <div id={id} role="menuitem" className="bp-menu-item"
        style={{ color: disabled ? "#85858e" : color === "danger" ? "#ff838b" : undefined }}
        onClick={disabled ? undefined : activate}>
        {Icon && <Icon style={{ height: "18px", width: "18px" }} />}
        <div><div>{label}</div>{subtext && <div className="bp-menu-hint">{subtext}</div>}</div>
        {checked && <span style={{width:"16px"}}>✓</span>}
        {children}
    </div>;
}

function MenuControlItem({ id, label, control, disabled }) {
    const ref = React.useRef(null);
    return <div id={id} className="bp-menu-control">
        <div>{label}</div>
        {control({ disabled }, ref)}
    </div>;
}

const MenuSliderControl = React.forwardRef(({ value, minValue = 0, maxValue = 100,
    onChange, disabled }, ref) => {
    const [draft, setDraft] = React.useState(value);
    React.useEffect(() => setDraft(value), [value]);
    return <input ref={ref} type="range" min={minValue} max={maxValue} value={draft}
        disabled={disabled} onChange={event => {
            const next = event.currentTarget.valueAsNumber;
            if (next === draft) return;
            setDraft(next);
            onChange?.(next);
        }} />;
});

const MenuSeparator = () => <div className="bp-menu-separator" />;
const MenuGroup = ({ label, children }) => <div role="group">
    {label && <div className="bp-menu-hint">{label}</div>}{children}
</div>;

export const components = {
    Menu, MenuItem, MenuControlItem, MenuSliderControl, MenuSeparator, MenuGroup,
    MenuCheckboxItem: MenuItem, MenuRadioItem: MenuItem
};

// The popup has a separate React root. Never flush or unmount a root from
// inside another render or the plugin's event handler.
export function installMenus(host) {
    let pending, closing = false;
    function close() {
        const root = document.popup;
        if (!root || closing) return;
        closing = true;
        delete document.popup;
        try { root.dispose(); }
        finally { closing = false; }
    }
    host.openContextMenu = (event, render, config = {}) => {
        event?.preventDefault?.();
        pending = { render, config };
    };
    host.closeContextMenu = () => {
        if (!closing && !pending) pending = null;
    };
    host.openImageModal = source => {
        const url = source?.url ?? source;
        if (url !== "betterphoenix:media/cover")
            throw Error("Only local media artwork is available");
        pending = { render: () => <div className="bp-menu" onClick={host.closeContextMenu}>
            <img src={url} style={{ height: "224px", width: "224px" }} />
        </div>, config: {} };
    };
    host.flushMenu = () => {
        if (pending === undefined) return;
        const request = pending;
        pending = undefined;
        close();
        if (!request) return;
        const { render, config } = request;
        const root = document.createElement("div");
        const element = typeof render === "function" ? render({ onClose: host.closeContextMenu }) : render;
        const unmount = mount(element, root);
        root.dispose = () => {
            const onClose = root.childNodes[0]?.childNodes[0]?.props?.onClose;
            try { onClose?.(); }
            finally {
                try { unmount(); }
                finally { config.onClose?.(); }
            }
        };
        root.close = close;
        document.popup = root;
    };
    host.clearMenus = () => { pending = undefined; close(); };
}
