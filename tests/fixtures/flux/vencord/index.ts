// SPDX-License-Identifier: Apache-2.0
import { findByProps } from "@webpack";
import { FluxDispatcher } from "@webpack/common";
import definePlugin from "@utils/types";

// This observer only needs metadata. A comment mentioning
// findByProps("vcSpotifyMarker") must not grant playback control.
if (findByProps("dispatch", "subscribe") !== FluxDispatcher) throw Error("Duplicate dispatchers");

globalThis.observed = [];
globalThis.emitLocal = event => FluxDispatcher.dispatch(event);

export default definePlugin({
    name: "FluxObserver",
    flux: {
        SPOTIFY_PLAYER_STATE(event) {
            globalThis.observed.push([this.name, event.track?.name ?? null, event.isPlaying]);
        },
        LOCAL_TEST({ value }) {
            globalThis.observed.push([this.name, value, FluxDispatcher.isDispatching()]);
            FluxDispatcher.dispatch({ type: "FOLLOW_UP", value: value + 1 });
            FluxDispatcher.wait(() => globalThis.observed.push(["wait", FluxDispatcher.isDispatching()]));
        },
        FOLLOW_UP({ value }) { globalThis.observed.push(["follow", value]); },
        THROW_SYNC() { throw Error("sync fixture error"); },
        async THROW_ASYNC() { throw Error("async fixture error"); }
    },
    stop() {
        if (globalThis.failStop) throw Error("stop fixture error");
    }
});
