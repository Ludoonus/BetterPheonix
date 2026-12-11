// @utils/lazyReact shim: upstream LazyComponent is React.lazy over a factory.
import React from "react";
export function LazyComponent(factory) {
    return React.lazy(factory);
}