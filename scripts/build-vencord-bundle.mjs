// Bundles unmodified upstream Vencord plugin sources with the shared
// host modules into a single IIFE the native QuickJS runtime loads.
//
// Dev-time only: esbuild, react and react-reconciler resolve from a dev scratch
// install (path via --esbuild-root or $VENCORD_ESBUILD_ROOT). Nothing npm is
// shipped in the distribution; the bundle output is checked in.
import { readFile } from "node:fs/promises";
import { createHash } from "node:crypto";
import { createRequire } from "node:module";
import path from "node:path";
import { fileURLToPath } from "node:url";

const project = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "..");
const args = process.argv.slice(2);
const read = (flag, fallback) => {
    const i = args.indexOf(flag);
    return i >= 0 && args[i + 1] ? args[i + 1] : fallback;
};
const esbuildRoot = read("--esbuild-root", process.env.VENCORD_ESBUILD_ROOT);
if (!esbuildRoot) {
    console.error("Pass --esbuild-root <dir-with-node-modules> or set VENCORD_ESBUILD_ROOT (dev-only esbuild/react install).");
    process.exit(2);
}
const { build } = createRequire(path.join(esbuildRoot, "noop.js"))("esbuild");

// Which plugin package to bundle; defaults to spotify-controls-js.
const pluginId = read("--plugin", "spotify-controls-js");
if (!/^[a-z0-9][a-z0-9-]*$/.test(pluginId)) throw new Error("Invalid package id");
if (args.includes("--source") && !args.includes("--out")) throw new Error("Supply --out for a custom source folder");
const source = path.resolve(read("--source", path.join(project, "plugins", pluginId, "upstream")));
const shim = path.join(project, "native", "plugins", "compat", "vencord");
const entry = path.join(source, "index");
const alias = {
    "@api/Settings": path.join(shim, "api-Settings.js"),
    "@api/Styles": path.join(shim, "api-Styles.js"),
    "@api/PluginManager": path.join(shim, "api-PluginManager.js"),
    "@components/ErrorBoundary": path.join(shim, "components-ErrorBoundary.jsx"),
    "@components/Flex": path.join(shim, "components-Flex.jsx"),
    "@components/Icons": path.join(shim, "components-Icons.jsx"),
    "@components/Paragraph": path.join(shim, "components-text.jsx"),
    "@components/Span": path.join(shim, "components-text.jsx"),
    "@shared/debounce": path.join(shim, "shared-debounce.js"),
    "@utils/constants": path.join(shim, "utils-constants.js"),
    "@utils/css": path.join(shim, "utils-css.js"),
    "@utils/discord": path.join(shim, "utils-discord.js"),
    "@utils/lazyReact": path.join(shim, "utils-lazyReact.js"),
    "@utils/misc": path.join(shim, "utils-misc.js"),
    "@utils/react": path.join(shim, "utils-react.js"),
    "@utils/text": path.join(shim, "utils-text.js"),
    "@utils/types": path.join(shim, "utils-types.js"),
    "@webpack/common": path.join(shim, "webpack-common.js"),
    "@webpack": path.join(shim, "webpack.js"),
    "@plugins/openInApp": path.join(shim, "plugins-openInApp.js"),
};
function shimPlugin() {
    return [
        {
        name: "vencord-env-shim",
        setup(builder) {
            builder.onResolve({ filter: /^betterphoenix:entry$/ }, () =>
                builder.resolve(entry, { resolveDir: source, kind: "import-statement" }));
            builder.onResolve({ filter: /\.css(\?managed)?$/ }, args => {
                const [name, query] = args.path.split("?");
                return { path: path.resolve(args.resolveDir, name), namespace: query || "stylesheet" };
            });
            for (const namespace of ["managed", "stylesheet"]) {
                builder.onLoad({ filter: /.*/, namespace }, async ({ path }) => {
                    const text = JSON.stringify(await readFile(path, "utf8"));
                    return { loader: "js", contents: namespace === "managed"
                        ? "export default " + text
                        : "globalThis.VencordHost.enableStyle(" + text + ");" };
                });
            }
            builder.onResolve({ filter: /^@(api|utils|components|webpack|plugins|shared)\// }, a => {
                const target = alias[a.path];
                if (!target) return null;
                return { path: target };
            });
            builder.onResolve({ filter: /^@webpack$/ }, a => ({ path: alias["@webpack"] }));
            },
        },
    ];
}

const dependencies = { "react": "19.2.0", "react-reconciler": "0.33.0", scheduler: "0.27.0", esbuild: "0.25.11" };
for (const [name, version] of Object.entries(dependencies)) {
    const pkg = JSON.parse(await readFile(path.join(esbuildRoot, "node_modules", name, "package.json"), "utf8"));
    if (pkg.version !== version) throw new Error("Expected " + name + "@" + version);
}
const license = await readFile(path.join(esbuildRoot, "node_modules/react/LICENSE"), "utf8");
const result = await build({
    banner: { js: "/*! Plugin sources retain their original licenses. See the adjacent upstream folder.\nReact, React Reconciler and Scheduler\n" + license + "*/" },
    absWorkingDir: project,
    entryPoints: [path.join(shim, "mount.js")],
    bundle: true,
    format: "iife",
    platform: "neutral",
    mainFields: ["module", "main"],
    minify: true,
    write: false,
    metafile: true,
    legalComments: "inline",
    jsx: "automatic",
    define: { "process.env.NODE_ENV": '"production"' },
    logLevel: "info",
    outfile: read("--out", path.join(project, "plugins", pluginId, "bundle", pluginId + "-bundle.js")),
    nodePaths: [path.join(esbuildRoot, "node_modules")],
    plugins: shimPlugin(),
});

const inputs = {};
for (const name of Object.keys(result.metafile.inputs).sort()) {
    const absolute = path.resolve(project, name.replace(/^(stylesheet|managed):/, ""));
    const rel = path.relative(source, absolute);
    if (path.isAbsolute(rel) || rel.startsWith("..")) continue;
    const text = (await readFile(absolute, "utf8")).replaceAll("\r\n", "\n");
    inputs[rel.split(path.sep).join("/")] = createHash("sha256").update(text).digest("hex");
}
if (!Object.keys(inputs).length) throw new Error("No original source files were bundled");
const { writeFile } = await import("node:fs/promises");
const file = result.outputFiles[0];
await writeFile(file.path, "// Upstream SHA-256 " + JSON.stringify(inputs) + "\n" + file.text);
console.log("Compiled " + Object.keys(inputs).length + " upstream files.");