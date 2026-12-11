// @api/Settings shim: upstream definePluginSettings backed by the host store.
export function definePluginSettings(descriptors) {
    const store = {};
    const onChangeCallbacks = {};
    for (const [key, descriptor] of Object.entries(descriptors)) {
        store[key] = descriptor.default;
        if (typeof descriptor.onChange === "function") onChangeCallbacks[key] = descriptor.onChange;
    }
    return {
        store,
        onChangeCallbacks,
        descriptors,
        set(key, value) {
            store[key] = value;
            const callback = onChangeCallbacks[key];
            if (callback) callback(value);
        },
    };
}