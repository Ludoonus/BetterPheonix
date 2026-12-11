// @utils/css shim: upstream classNameFactory semantics.
export function classNameFactory(prefix) {
    return name => `${prefix}-${name}`;
}