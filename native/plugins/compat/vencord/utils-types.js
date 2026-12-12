// @utils/types shim: plugin definition passthrough and option types.
export const OptionType = {
    BOOLEAN: 0,
    STRING: 1,
    FLOAT: 2,
    SELECT: 3,
    SLIDER: 4,
    COLORPICKER: 5,
    ROLE: 6,
    MARKDOWN: 7,
    FILE: 8,
    ACTION: 9,
    SORT: 10,
};

export default function definePlugin(plugin) {
    // Upstream plugins are plain objects; keep them untouched.
    return plugin;
}