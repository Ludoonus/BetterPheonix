// @api/Styles shim: managed stylesheet injection into the viewport DOM.
// Lazy lookup: the bundle is one IIFE and module init runs before the
// host object is assigned, so capture at call time, not module time.
export function enableStyle(css) {
    globalThis.VencordHost.enableStyle(css);
}
export function disableStyle(css) {
    globalThis.VencordHost.disableStyle(css);
}