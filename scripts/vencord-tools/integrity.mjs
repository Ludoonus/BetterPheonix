// SPDX-License-Identifier: Apache-2.0
import { createHash } from "node:crypto";
import { readFile, readdir } from "node:fs/promises";
import { fileURLToPath } from "node:url";
import path from "node:path";

const root = fileURLToPath(new URL("../../", import.meta.url));
const host = "native/plugins/compat/vencord/";
const tools = "scripts/vencord-tools/";

// Line arrays preserve the exact upstream bytes, including whitespace on
// blank lines. Always verify the decoded content used by the worker.
export async function assetBytes(item) {
    const name = item.text ? tools + item.text : "plugins/" + item.sprite;
    const raw = await readFile(path.join(root, name));
    const data = name.endsWith(".lines.json") ? Buffer.from(JSON.parse(raw.toString()).join("\n")) : raw;
    if (createHash("sha256").update(data).digest("hex") !== item.sha256)
        throw Error("Pinned offline resource differs from source: " + name);
    return data;
}

export async function toolHashes() {
    const files = ["scripts/vencord-aliases.mjs",
        ...["build.mjs", "embed.mjs", "integrity.mjs", "compiler.js", "load.js", "package.json", "package-lock.json", "NOTICE.txt",
            "assets.json", "compiler.min.js", "host.min.js"].map(name => tools + name),
        ...(await readdir(path.join(root, host))).filter(name => /\.(?:cjs|jsx?)$/.test(name)).map(name => host + name)];
    const assets = JSON.parse(await readFile(path.join(root,tools,"assets.json"),"utf8"));
    for (const item of assets) await assetBytes(item);
    const manifest = [];
    for (const name of files.sort()) {
        const data = (await readFile(path.join(root,name),"utf8")).replaceAll("\r\n","\n");
        manifest.push(createHash("sha256").update(data).digest("hex") + "  " + name);
    }
    return manifest.join("\n") + "\n";
}
