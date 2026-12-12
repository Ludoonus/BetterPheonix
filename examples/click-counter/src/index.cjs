// SPDX-License-Identifier: Apache-2.0
const label = require("./label");
const style = require("../counter.css");

module.exports = class ClickCounter {
    start() {
        let count = Number(localStorage.getItem("count") || 0);
        const button = BdApi.DOM.createElement("button", {
            className: "example-counter",
            textContent: label(count)
        });
        button.addEventListener("click", () => {
            localStorage.setItem("count", String(++count));
            button.textContent = label(count);
            BdApi.UI.showToast(button.textContent);
        });
        BdApi.DOM.addStyle("counter", style);
        document.body.appendChild(button);
        this.button = button;
    }
    stop() {
        this.button?.remove();
        BdApi.DOM.removeStyle("counter");
    }
};
