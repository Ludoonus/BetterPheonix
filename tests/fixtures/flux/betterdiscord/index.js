/**
 * @name DispatcherObserver
 * @version 1.0.0
 * @author BetterPhoenix
 * @license Apache-2.0
 */
const { Webpack } = new BdApi("DispatcherObserver");
const bus = Webpack.getModule(Webpack.Filters.byKeys("dispatch", "subscribe"));
if (bus !== BdApi.Webpack.getByKeys("wait", "unsubscribe")) throw Error("Dispatcher identity");

globalThis.observed = [];
globalThis.emitLocal = event => bus.dispatch(event);

function onPlayer(event) {
    globalThis.observed.push(["DispatcherObserver", event.track?.name ?? null, event.isPlaying]);
}

module.exports = {
    start() {
        bus.subscribe("SPOTIFY_PLAYER_STATE", onPlayer);
        bus.subscribe("SPOTIFY_PLAYER_STATE", onPlayer);
        const once = () => {
            bus.unsubscribe("LOCAL_TEST", once);
            bus.subscribe("LOCAL_TEST", () => globalThis.observed.push("later"));
            globalThis.observed.push("first");
        };
        bus.subscribe("LOCAL_TEST", once);
        bus.subscribe("LOCAL_TEST", () => globalThis.observed.push("second"));
    },
    stop() {
        bus.unsubscribe("SPOTIFY_PLAYER_STATE", onPlayer);
        // Deliberately leave the LOCAL_TEST listeners for host cleanup.
    }
};
