// Bundles unmodified upstream Vencord plugin sources with the shared
// environment shim into a single CJS file the native QuickJS runtime loads.
//
// Dev-time only: esbuild, react and react-dom resolve from a dev scratch
// install (path via --esbuild-root or $VENCORD_ESBUILD_ROOT). Nothing npm is
// shipped in the distribution; the bundle output is checked in.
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
const shim = path.join(project, "plugins", pluginId, "shim");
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
const cssAlias = {
    "./hoverOnly.css?managed": path.join(shim, "css-hover-only.js"),
    "./spotifyStyles.css": path.join(shim, "css-spotify-styles.js"),
};

function shimPlugin() {
    return [
        {
        name: "vencord-env-shim",
        setup(builder) {
            builder.onResolve({ filter: /\.css(\?managed)?$/ }, a => {
                const target = cssAlias[a.path];
                if (!target) return null;
                return { path: target };
            });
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

const result = await build({
    absWorkingDir: project,
    entryPoints: [path.join(shim, "mount.js")],
    bundle: true,
    format: "iife",
    platform: "browser",
    jsx: "automatic",
    define: { "process.env.NODE_ENV": '"production"' },
    logLevel: "info",
    outfile: read("--out", path.join(project, "plugins", pluginId, "bundle", pluginId + "-bundle.js")),
    nodePaths: [path.join(esbuildRoot, "node_modules")],
    plugins: shimPlugin(),
});

console.log(result.errors.length ? "FAILED" : "ok");
process.exit(result.errors.length ? 1 : 0);