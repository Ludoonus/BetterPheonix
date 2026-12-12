// SPDX-License-Identifier: Apache-2.0
// Runs inside the enabled plugin's worker. Dependencies can only come from
// the staged module graph or the same host adapters used by fixture builds.
import { hostImports } from "betterphoenix:imports";
// Discard resource copies produced by older importers. The worker serves pinned URLs.
delete globalThis.__bpResources;
const [entry, files] = globalThis.__bpSource;
delete globalThis.__bpSource;
const cache = new Map();
function load(key) {
    if (hostImports.has(key)) return hostImports.get(key);
    if (cache.has(key)) return cache.get(key).exports;
    const record = files.get(key);
    if (!record) throw Error("Missing plugin module " + key);
    const [dependencies, init] = record;
    const module = { exports: {} };
    cache.set(key, module);
    init(module, module.exports, specifier => {
        if (!Object.hasOwn(dependencies, specifier)) throw Error("Unsupported require: " + specifier);
        return load(dependencies[specifier]);
    });
    return module.exports;
}
const plugin = load(entry).default;
if (!plugin || typeof plugin.name !== "string") throw Error("Missing Vencord plugin definition");
export default plugin;
