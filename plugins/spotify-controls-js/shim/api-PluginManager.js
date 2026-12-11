// @api/PluginManager shim.
const host = globalThis.VencordHost;
export function isPluginEnabled(name) {
    return host.isPluginEnabled(name);
}