// SPDX-License-Identifier: Apache-2.0
// This closure is shared by the worker's plugin APIs. There is no global
// application event bus or cross-worker sharing of JavaScript objects.
R"FLUX(
    const flux = (() => {
        const listeners = new Map();
        const queue = [];
        let count = 0, draining = false, dispatching = false;
        function report(type, error) {
            try { console.error("Flux " + type, String(error)); } catch {}
        }
        function call(type, fn, event) {
            try {
                const result = fn(event);
                if (result instanceof Promise) result.catch(error => report(type, error));
            } catch (error) { report(type, error); }
        }
        function enqueue(item) {
            // Keep secondary dispatches behind the current listener snapshot.
            // Bound the whole drain, including a handler that enqueues itself.
            if (queue.length >= 1024) throw RangeError("Too many nested Flux actions");
            queue.push(item);
            if (draining) return;
            draining = true;
            try {
                for (let i = 0; i < queue.length; i++) {
                    const {type, event, after} = queue[i];
                    if (after) { call("wait", after); continue; }
                    const group = listeners.get(type);
                    if (!group) continue;
                    dispatching = true;
                    try {
                        for (const fn of [...group]) call(type, fn, event);
                    } finally { dispatching = false; }
                }
            } finally {
                queue.length = 0;
                draining = false;
            }
        }
        const dispatcher = {
            subscribe(type, fn) {
                if (typeof type !== "string" || !type || typeof fn !== "function")
                    throw TypeError("Expected an event name and callback");
                let group = listeners.get(type);
                if (group?.has(fn)) return;
                if (count >= 4096) throw RangeError("Too many Flux subscriptions");
                if (!group) listeners.set(type, group = new Set());
                group.add(fn);
                count++;
            },
            unsubscribe(type, fn) {
                const group = listeners.get(type);
                if (!group?.delete(fn)) return;
                if (!group.size) listeners.delete(type);
                count--;
            },
            isDispatching() { return dispatching; },
            wait(fn) {
                if (typeof fn !== "function") throw TypeError("Expected a callback");
                enqueue({after: fn});
            },
            dispatch(event) {
                const type = event?.type ?? event?.eventType;
                if (typeof type !== "string" || !type) throw TypeError("Missing Flux event type");
                enqueue({type, event});
                return Promise.resolve();
            }
        };
        return {
            dispatcher,
            clear() { listeners.clear(); queue.length = 0; count = 0; },
            media(state) {
                if (!listeners.has("SPOTIFY_PLAYER_STATE")) return;
                const event = {
                    type: "SPOTIFY_PLAYER_STATE",
                    track: state.active ? {
                        id: "", name: state.title, duration: state.duration, isLocal: true,
                        artists: state.artist ? [{name: state.artist, id: ""}] : [],
                        album: {id: "", name: state.album, image: state.cover ?
                            {url: "betterphoenix:media/cover", width: 80, height: 80} : null}
                    } : null,
                    device: state.active ? {is_active: true} : null,
                    position: state.position, isPlaying: state.playing, shuffle: state.shuffle,
                    volumePercent: state.volume, actual_repeat: state.repeat
                };
                // Flush UI changes only when the plugin loaded a renderer.
                if (globalThis.VencordHost?.dispatch) globalThis.VencordHost.dispatch(event);
                else if (renderer) renderer.ReactDOM.flushSync(() => dispatcher.dispatch(event));
                else dispatcher.dispatch(event);
            }
        };
    })();
)FLUX"
