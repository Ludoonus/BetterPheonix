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