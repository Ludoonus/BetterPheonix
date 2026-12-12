/**
 * @name WelcomeBack
 * @author BetterPhoenix
 * @version 1.0.0
 * @description Shows a local welcome and remembers how many times the plugin started.
 */
// SPDX-License-Identifier: Apache-2.0
module.exports = class WelcomeBack {
    start() {
        const { Data, UI } = new BdApi("WelcomeBack");
        const settings = Data.load("settings") ?? { starts: 0, showCount: true };
        settings.starts++;
        Data.save("settings", settings);
        UI.showToast(settings.showCount ? "Welcome back! Start " + settings.starts : "Welcome back!");
        this.row = document.createElement("div");
        this.row.style.background = "#263c4b";
        this.row.style.height = "32px";
        this.row.textContent = "Welcome back!";
        document.body.appendChild(this.row);
        this.timer = setTimeout(() => this.hide(), 3500);
    }

    hide() {
        if (this.row) document.body.removeChild(this.row);
        this.row = null;
    }

    stop() {
        clearTimeout(this.timer);
        this.hide();
    }
};
