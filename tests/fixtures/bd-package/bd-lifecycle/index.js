// Classic BetterDiscord plugin: CommonJS exports with start/stop lifecycle.
module.exports = {
    start() {
        console.log("bd-lifecycle-start");
    },
    stop() {
        console.log("bd-lifecycle-stop");
    },
};