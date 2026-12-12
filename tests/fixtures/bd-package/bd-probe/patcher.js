/**
 * @name PatcherProbe
 * @version 1.0.0
 * @author BetterPhoenix
 * @license Apache-2.0
 */
const api = new BdApi("PatcherProbe");
const bound = api.Patcher;
const shared = BdApi.Patcher;

function check(value, message) {
    if (!value) throw Error(message);
}

function exercise() {
    const trace = [];
    class Counter {
        constructor(value) { this.value = value; }
        add(amount) { trace.push("add"); return this.value + amount; }
    }
    const proto = Counter.prototype;
    const counter = new Counter(10);
    const original = proto.add;
    original.displayName = "Add";
    bound.before(proto, "add", (self, args) => {
        trace.push(self === counter && Array.isArray(args) ? "before" : "incorrect");
        args[0]++;
    });
    const remove = shared.instead("Outer", proto, "add", (self, args, next) => {
        trace.push("outer");
        return next.apply(self, args) + 1;
    });
    bound.instead(proto, "add", (self, args, next) => {
        trace.push("inner");
        next.call(self, args[0] * 2);
    });
    bound.after(proto, "add", (self, args, result) => {
        trace.push("after");
        return result + args[0];
    });
    check(counter.add(2) === 20 && trace.join() === "before,outer,inner,add,after", "call order");
    check(proto.add.__originalFunction === original && proto.add.displayName === "Add" &&
        String(proto.add) === String(original), "method metadata");
    check(bound.getPatchesByCaller().length === 3 &&
        shared.getPatchesByCaller("Outer")[0].unpatch === remove, "ownership");
    bound.unpatchAll();
    check(counter.add(2) === 13 && shared.getPatchesByCaller("PatcherProbe").length === 0, "caller cleanup");
    remove();
    remove();
    check(proto.add === original && !Object.keys(proto).includes("add"), "prototype restored");

    let cancel;
    bound.before(proto, "add", () => { cancel(); throw Error("expected callback failure"); });
    cancel = bound.after(proto, "add", () => -10);
    bound.after(proto, "add", () => { throw Error("expected callback failure"); });
    check(counter.add(3) === 13, "mutation or exception isolation");
    shared.unpatchAll("PatcherProbe");
    bound.instead(proto, "add", () => false);
    check(counter.add(1) === false, "false replacement");
    bound.unpatchAll();
    bound.after(proto, "add", () => 0);
    check(counter.add(1) === 0, "zero replacement");
    bound.unpatchAll();
    check(proto.add === original, "cleanup");

    const bus = api.Webpack.getByKeys("dispatch", "subscribe");
    const saved = bus.dispatch;
    let received;
    const watch = event => { received = event.value; };
    bus.subscribe("PATCHER_LOCAL", watch);
    bound.before(bus, "dispatch", (_, args) => {
        args[0] = { ...args[0], value: 42 };
    });
    bus.dispatch({type: "PATCHER_LOCAL", value: 7});
    check(received === 42, "dispatcher mutation");
    bound.unpatchAll();
    bus.dispatch({type: "PATCHER_LOCAL", value: 7});
    check(received === 7 && bus.dispatch === saved, "dispatcher restored");
    bus.unsubscribe("PATCHER_LOCAL", watch);
}

module.exports = {
    start() {
        check(bound.getPatchesByCaller().length === 0, "stale patches on restart");
        exercise();
        // Keep one method wrapped until host teardown.
        bound.after(api.Webpack.getByKeys("dispatch", "subscribe"), "isDispatching", () => true);
        api.UI.showToast("PatcherProbe passed");
    },
    stop() {}
};
