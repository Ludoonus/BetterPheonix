// SPDX-License-Identifier: Apache-2.0
// Rebuild the embedded import tools. End users do not run this script.
import path from "node:path";
import { createHash } from "node:crypto";
import { fileURLToPath } from "node:url";
import { readFile, writeFile, readdir } from "node:fs/promises";
import { createRequire } from "node:module";
import { toolHashes } from "./integrity.mjs";
import { aliases } from "../vencord-aliases.mjs";

const here = path.dirname(fileURLToPath(import.meta.url));
const root = path.resolve(here, "../..");
const shim = path.join(root, "native/plugins/compat/vencord");
const tools = path.resolve(process.argv[2] || here);
const modules = path.join(tools, "node_modules");
const { build } = createRequire(path.join(tools, "package.json"))("esbuild");
const supported = [...Object.keys(aliases), "react", "react/jsx-runtime"];
const imports = supported.map((key,i) => "import * as m" + i + " from " + JSON.stringify(key) + ";").join("\n")
    + "\nexport const hostImports = new Map([" + supported.map((key,i) =>
        "[" + JSON.stringify(key) + ",Object.assign({__esModule:true},m" + i + ")]").join(",") + "]);";

const resources = JSON.parse(await readFile(path.join(here,"assets.json"),"utf8"));
for (const entry of resources) {
    const data = await readFile(entry.text ? path.join(here,entry.text) : path.join(root,"plugins",entry.sprite));
    if (createHash("sha256").update(data).digest("hex") !== entry.sha256) throw Error("Changed resource " + entry.url);
    if (entry.text) entry.text = data.toString();
}
const packages = new Set();
for (const [file,source] of [["compiler", path.join(here, "compiler.js")], ["host", path.join(shim, "mount.js")]]) {
    const result = await build({
        entryPoints: [source], bundle: true, write: false, format: "iife", minify: true,
        absWorkingDir: root, platform: "neutral", mainFields: ["module","main"],
        charset: "ascii", jsx: "automatic", metafile: true, legalComments: "none",
        define: { global:"globalThis", "process.env.NODE_ENV": '"production"', BP_IMPORTS: JSON.stringify(supported), BP_RESOURCES: JSON.stringify(resources) },
        nodePaths: [modules],
        plugins: [{name:"host-imports", setup(b) {
            b.onResolve({filter:/^betterphoenix:imports$/}, () => ({path:"imports", namespace:"host"}));
            b.onLoad({filter:/.*/,namespace:"host"}, () => ({contents:imports,resolveDir:shim}));
            b.onResolve({filter:/^betterphoenix:entry$/}, () => ({path:path.join(here, "load.js")}));
            b.onResolve({filter:/^@/}, ({path:key}) => aliases[key] ? { path:path.join(shim,aliases[key]) } : undefined);
        }}]
    });
    const output = result.outputFiles[0].text;
    for (const [name, info] of Object.entries(Object.values(result.metafile.outputs)[0].inputs)) {
        if (!info.bytesInOutput) continue;
        const resolved = path.resolve(root,name);
        if (!resolved.includes("node_modules")) continue;
        const parts = resolved.split(path.sep+"node_modules"+path.sep).at(-1).split(path.sep);
        packages.add(parts.slice(0,parts[0].startsWith("@")?2:1).join("/"));
    }
    await writeFile(path.join(here, file + ".min.js"), output);
    console.log(file, output.length);
}
const notices = [];
for (const name of [...packages].sort()) {
    const base = path.join(modules,name);
    const meta = JSON.parse(await readFile(path.join(base,"package.json"),"utf8"));
    const license = (await readdir(base)).find(f => /^licen[cs]e(\.(txt|md))?$/i.test(f));
    if (!license) throw Error("Missing license for " + name);
    notices.push(name + " " + meta.version + "\n" + (await readFile(path.join(base,license),"utf8")).replaceAll("\r\n","\n").trim());
}
console.log([...packages].sort().join(", "));
await writeFile(path.join(here, "NOTICE.txt"), notices.join("\n\n") + "\n");
await writeFile(path.join(here, "SHA256SUMS"), await toolHashes());
