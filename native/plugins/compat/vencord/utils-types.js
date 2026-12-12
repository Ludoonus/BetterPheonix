// @utils/types shim: plugin definition passthrough and option types.
export const OptionType = {
    STRING: 0, NUMBER: 1, BIGINT: 2, BOOLEAN: 3, SELECT: 4, SLIDER: 5, COMPONENT: 6, CUSTOM: 7
};

export default function definePlugin(plugin) {
    // Upstream plugins are plain objects; keep them untouched.
    return plugin;
}