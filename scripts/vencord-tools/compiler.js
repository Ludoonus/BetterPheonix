// SPDX-License-Identifier: Apache-2.0
// Compiler-only realm. No plugin code or module initializers run here.
import { transform } from "sucrase";
import { parse } from "es-module-lexer/js";

const allowed = new Set(BP_IMPORTS);
const maxModules = 96;
function local(from, request) {
    const parts = from.split("/");
    parts.pop();
    for (const part of request.split("/")) {
        if (part === ".") continue;
        if (part === "..") {
            if (!parts.length) throw Error("Import leaves the selected plugin folder.");
            parts.pop();
        } else {
            if (!/^[\w.-]+$/.test(part) || part.endsWith(".")) throw Error("Unsupported local path " + request);
            parts.push(part);
        }
    }
    const path = parts.join("/");
    if (!path) return ["index.tsx", "index.ts", "index.js", "index.jsx"];
    if (/\.(css|tsx?|jsx?)$/.test(path)) return [path];
    return [".tsx", ".ts", ".jsx", ".js", "/index.tsx", "/index.ts", "/index.jsx", "/index.js"]
        .map(ext => path + ext);
}

globalThis.compilePlugin = function(entry) {
    const sources = new Map();
    const modules = new Map();
    let name, media = false;
    function resolve(from, specifier) {
        if (allowed.has(specifier)) return specifier;
        const managed = specifier.endsWith(".css?managed");
        const request = managed ? specifier.slice(0, -8) : specifier;
        if (!/^\.{1,2}(\/|$)/.test(request))
            throw Error(from + " needs an unsupported import: " + request);
        for (const file of local(from, request)) {
            let source = sources.get(file);
            if (source == null) {
                source = readSource(file);
                if (source == null) continue;
                sources.set(file, source);
            }
            const key = file + (managed ? "?managed" : "");
            if (modules.has(key)) return key;
            if (modules.size >= maxModules) throw Error("Plugin has too many imports.");
            const item = { deps: Object.create(null), code: "" };
            modules.set(key, item);
            if (file.endsWith(".css")) {
                const text = JSON.stringify(source);
                item.code = managed ? "module.exports=" + text : "globalThis.VencordHost.enableStyle(" + text + ")";
            } else {
                const options = { transforms: ["typescript"], disableESTransforms: true,
                    production: true, jsxRuntime: "automatic", filePath: file };
                if (file.endsWith("x")) options.transforms.push("jsx");
                const esm = transform(source, options).code;
                // Preserve cycles by registering the record before descending.
                for (const ref of parse(esm, file)[0]) {
                    if (ref.d !== -1 || typeof ref.n !== "string")
                        throw Error(file + " uses a dynamic import or import.meta.");
                    item.deps[ref.n] = resolve(file, ref.n);
                }
                item.code = transform(esm, { transforms: ["imports"], disableESTransforms: true, filePath: file }).code;
                if (file === entry) {
                    const match = /\bdefinePlugin\s*\(\s*\{\s*(?:[^{};]*?,\s*)?name\s*:\s*["']([\w .-]{1,80})["']/.exec(esm);
                    if (!match || !/^[A-Za-z0-9][\w .-]*$/.test(match[1]) || /[. ]$/.test(match[1]))
                        throw Error("Expected definePlugin with a literal plugin name in " + file + ".");
                    name = match[1];
                }
                if (/\b(?:SPOTIFY_PLAYER_STATE|vcSpotifyMarker|getActiveSocketAndDevice)\b/.test(esm)) media = true;
            }
            return key;
        }
        throw Error("Missing " + request + " imported from " + from + ".");
    }
    const main = resolve("root", "./" + entry);
    const files = [...modules].map(([key, { code, deps }]) =>
        "[" + JSON.stringify(key) + ",[" + JSON.stringify(deps) +
        ",function(module,exports,require){\n" + code + "\n}]]");
    const body = "globalThis.__bpSource = [" + JSON.stringify(main) + ",new Map([\n" + files.join(",\n") + "\n])];\n";
    // Each request must match an immutable cached URL. Never execute a
    // network response or copy unrelated files from the source directory.
    const assets = BP_RESOURCES.filter(resource => [...sources.values()].some(s => s.includes(resource.url)));
    const texts = assets.filter(a => a.text).map(a => [a.url, a.text]);
    return { name, media, sprite: assets.find(a => a.sprite)?.sprite ?? "",
        body: "globalThis.__bpResources = " + JSON.stringify(texts) + ";\n" + body };
};
