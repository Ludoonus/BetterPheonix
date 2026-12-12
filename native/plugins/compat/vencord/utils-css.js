// SPDX-License-Identifier: Apache-2.0
export function classNameFactory(prefix) {
    return (...parts) => parts.flat().filter(Boolean).map(name => prefix + name).join(" ");
}
