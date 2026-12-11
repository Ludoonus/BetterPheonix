// @webpack shim: module lookup backed by the native host registry.
const host = globalThis.VencordHost;

export function findByProps(...props) {
    return host.findByProps(...props);
}

export function findByPropsLazy(...props) {
    return host.findByPropsLazy(...props);
}

export function proxyLazyWebpack(factory) {
    let value;
    let loaded = false;
    return new Proxy(function () {}, {
        get(_target, prop) {
            if (!loaded) {
                value = factory();
                loaded = true;
            }
            return value[prop];
        },
        apply(_target, _thisArg, args) {
            if (!loaded) {
                value = factory();
                loaded = true;
            }
            return value(...args);
        },
    });
}