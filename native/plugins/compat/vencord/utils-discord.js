// @utils/discord shim: toast copy and image modal, host-backed.
const host = globalThis.VencordHost;
export function copyWithToast(text, toast) {
    host.copyWithToast(text, toast);
}
export function openImageModal(url, title, artists) {
    host.openImageModal(url, title, artists);
}