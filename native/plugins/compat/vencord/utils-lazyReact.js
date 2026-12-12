// SPDX-License-Identifier: Apache-2.0
import React from "react";
export function LazyComponent(factory) {
    let Component;
    return props => React.createElement(Component ??= factory(), props);
}
