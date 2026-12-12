// SPDX-License-Identifier: Apache-2.0
// Compiler-only realm. No plugin code or module initializers run here.
import { transform } from "sucrase";
import { parse as parseSyntax } from "sucrase/dist/esm/parser/index.js";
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

// Read only the exported definition. The pinned Sucrase parser labels
// object keys with their owning brace, even inside TSX, strings and comments.
function definition(source, file, tokens) {
    const text = i => tokens[i] ? source.slice(tokens[i].start, tokens[i].end) : "";
    const calls = [];
    for (let i = 0; i < tokens.length; ++i)
        if (text(i) === "definePlugin" && text(i+1) === "(" && text(i+2) === "{") calls.push(i);
    const start = calls.find(i => text(i-2) === "export" && text(i-1) === "default") ??
        (calls.length === 1 ? calls[0] : -1);
    const fail = message => { throw Error(message + " in " + file + "."); };
    if (start < 0) fail("Expected export default definePlugin");
    const owner = tokens[start+2].contextId;
    const literal = i => {
        const match = /^(["'])([A-Za-z0-9][\w .-]{0,79})\1$/.exec(text(i));
        if (!match || /[. ]$/.test(match[2])) fail("Expected a literal plugin ID");
        return match[2];
    };
    const endValue = i => {
        if (![",", "}"].includes(text(i))) fail("Use literal plugin metadata");
    };
    let name, dependencies;
    for (let i = start + 3; i < tokens.length; ++i) {
        if (tokens[i].contextId !== owner) continue;
        if (text(i) === "}") break;
        const key = text(i).replace(/^['"]|['"]$/g, "");
        if (key !== "name" && key !== "dependencies") continue;
        if (text(i+1) !== ":") fail("Expected a literal " + key);
        if (key === "name") {
            if (name) fail("Duplicate plugin name");
            name = literal(i+2);
            endValue(i+3);
            continue;
        }
        if (dependencies || text(i+2) !== "[") fail("Expected one literal dependencies array");
        dependencies = [];
        let j = i + 3;
        while (text(j) !== "]") {
            const id = literal(j++);
            if (!dependencies.includes(id)) dependencies.push(id);
            if (dependencies.length > 32) fail("Too many plugin dependencies");
            if (text(j) === "]") break;
            if (text(j++) !== ",") fail("Expected a list of plugin IDs");
        }
        endValue(j+1);
    }
    if (!name) fail("Expected definePlugin with a literal plugin name");
    return { name, dependencies: (dependencies || []).join(",") };
}

globalThis.compilePlugin = function(entry) {
    const sources = new Map();
    const modules = new Map();
    let metadata, media = false, control = false;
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
                if (file === entry || /\b(?:SPOTIFY_PLAYER_STATE|vcSpotifyMarker)\b/.test(esm)) {
                    const { tokens } = parseSyntax(esm, false, false, false);
                    if (file === entry) metadata = definition(esm, file, tokens);
                    const token = i => tokens[i] ? esm.slice(tokens[i].start, tokens[i].end) : "";
                    for (let i = 0; i < tokens.length; ++i) {
                        const key = token(i);
                        if (/^(?:SPOTIFY_PLAYER_STATE|["']SPOTIFY_PLAYER_STATE["'])$/.test(key)) media = true;
                        if (/^["']vcSpotifyMarker["']$/.test(key) && token(i-1) === "(" &&
                            ["findByProps", "findByPropsLazy"].includes(token(i-2))) {
                            media = control = true;
                        }
                    }
                }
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
    return { ...metadata, media, control, sprite: assets.find(a => a.sprite)?.sprite ?? "", body };
};
