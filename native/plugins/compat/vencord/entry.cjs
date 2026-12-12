// SPDX-License-Identifier: Apache-2.0
// Both entry points share one embedded React and reconciler. Esbuild keeps
// module initialization inside each branch, so loading the BetterDiscord
// renderer never evaluates Vencord's bootstrap or the plugin source.
module.exports = useVencord => useVencord
    ? require("./mount")
    : require("./betterdiscord").load();
