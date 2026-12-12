import { createHash } from "node:crypto";
import { readFile, readdir } from "node:fs/promises";
import { fileURLToPath } from "node:url";
import path from "node:path";
import assert from "node:assert/strict";

const root = fileURLToPath(new URL("../plugins/", import.meta.url));
const prefix = "// Upstream SHA-256 ";
for (const id of ["spotify-controls-js", "spotify-crack-js"]) {
    const folder = path.join(root, id);
    const upstream = path.join(folder, "upstream");
    const bundle = await readFile(path.join(folder, "bundle", id + "-bundle.js"), "utf8");
    assert.ok(bundle.startsWith(prefix), id + " missing source hashes");
    const manifest = JSON.parse(bundle.slice(prefix.length, bundle.indexOf("\n")));
    const actual = {};
    for (const file of await readdir(upstream, { recursive: true, withFileTypes: true })) {
        if (file.isDirectory()) continue;
        assert.ok(file.isFile(), "Expected a regular source file");
        const absolute = path.join(file.parentPath, file.name);
        const relative = path.relative(upstream, absolute).split(path.sep).join("/");
        const text = (await readFile(absolute, "utf8")).replaceAll("\r\n", "\n");
        actual[relative] = createHash("sha256").update(text).digest("hex");
    }
    assert.ok(Object.keys(actual).length);
    assert.deepEqual(manifest, actual, id + " source manifest differs from upstream files. Rebuild the bundle.");
    console.log(id + " matches " + Object.keys(actual).length + " source hashes.");
}
