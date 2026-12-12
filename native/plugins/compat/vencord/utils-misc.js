// @utils/misc shim.
export function classes(...values) {
    return values.filter(Boolean).join(" ");
}