// Original-source-free fixture for the shared adapter contract gate.
console.log("contract-probe-start");
localStorage.setItem("probe", "ok");
console.log("stored:" + localStorage.getItem("probe"));
setTimeout(function () { console.log("timer-fired"); }, 150);
try {
    BdApi;
    console.log("bdapi:accepted");
} catch (err) {
    console.log("bdapi:rejected");
}
BdApi.DataStore.set("SharedContractProbe", "volume", "7");
console.log("datastore:" + BdApi.DataStore.get("SharedContractProbe", "volume"));
BdApi.DataStore.delete("SharedContractProbe", "volume");
console.log("after-delete:" + String(BdApi.DataStore.get("SharedContractProbe", "volume")));
try {
    BdApi.UI.showToast("Ready");
    console.log("ui:accepted");
} catch (err) {
    console.log("ui:rejected");
}