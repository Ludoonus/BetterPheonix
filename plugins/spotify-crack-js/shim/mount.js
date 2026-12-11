// Mount for the ORIGINAL Vencord SpotifyCrack plugin inside the shared JS
// runtime. SpotifyCrack is a pure webpack-patch plugin: its three behaviors
// (premium profile spoof, no auto-pause, keep activity on idle) are edits to
// Discord's own JS bundle, found by source regex. The native client exposes
// no webpack module registry, so the patches are registered verbatim and the
// host reports them; applying them requires native policy hooks (SCR gates),
// never a silent no-op claim.
import plugin from "../upstream/index.ts";

globalThis.VencordHost = globalThis.VencordHost || {};
globalThis.VencordHost.registerPlugin = (p) => {
    // Hand the original plugin object (settings + patches) to the host so the
    // native side can report exactly what it declared.
    if (typeof globalThis.__bpRegisterPlugin === "function") globalThis.__bpRegisterPlugin(p);
};

if (typeof plugin.start === "function") plugin.start();
globalThis.__bpRegisterPlugin && globalThis.__bpRegisterPlugin(plugin);