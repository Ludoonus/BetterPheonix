// SPDX-License-Identifier: Apache-2.0
import { createHash } from "node:crypto";
import { readFile, readdir } from "node:fs/promises";
import { fileURLToPath } from "node:url";
import path from "node:path";

const root = fileURLToPath(new URL("../../", import.meta.url));
const host = "native/plugins/compat/vencord/";
const tools = "scripts/vencord-tools/";

export async function toolHashes() {
    const files = ["scripts/vencord-aliases.mjs",
        ...["build.mjs", "compiler.js", "load.js", "package.json", "package-lock.json", "NOTICE.txt",
            "assets.json", "compiler.min.js", "host.min.js"].map(name => tools + name),
        ...(await readdir(path.join(root, host))).filter(name => /\.jsx?$/.test(name)).map(name => host + name)];
    const assets = JSON.parse(await readFile(path.join(root,tools,"assets.json"),"utf8"));
    for (const item of assets) {
        const name = item.text ? tools + item.text : "plugins/" + item.sprite;
        const data = await readFile(path.join(root,name));
        if (createHash("sha256").update(data).digest("hex") !== item.sha256)
            throw Error("Pinned offline resource differs from source: " + name);
    }
    const manifest = [];
    for (const name of files.sort()) {
        const data = (await readFile(path.join(root,name),"utf8")).replaceAll("\r\n","\n");
        manifest.push(createHash("sha256").update(data).digest("hex") + "  " + name);
    }
    return manifest.join("\n") + "\n";
}
