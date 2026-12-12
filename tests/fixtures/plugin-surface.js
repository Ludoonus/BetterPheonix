// SPDX-License-Identifier: Apache-2.0
// Two deliberately different frames expose stale files and swapped color channels.
globalThis.state = { calls: 0, nested: 0, cancelled: 0, a: 0, b: 0 };
module.exports = {
  start() {
    if (this !== module.exports) throw Error('wrong lifecycle receiver');
    state.animation = [];
    window.requestAnimationFrame(t => {
      state.animation.push(t);
      cancelAnimationFrame(laterFrame);
      requestAnimationFrame(next => state.animation.push(next));
    });
    const laterFrame = requestAnimationFrame(() => state.cancelled++);
    const unused = requestAnimationFrame(() => state.cancelled++);
    window.cancelAnimationFrame(unused);
    requestAnimationFrame(() => state.animation.push(7));
    this.row = document.createElement('div');
    this.row.textContent = 'BetterPhoenix';
    this.row.style.background = '#c34129';
    this.row.style.height = '22px';
    document.body.appendChild(this.row);
    const sibling = document.createElement("div");
    document.body.insertBefore(sibling, this.row);
    if (document.body.childNodes[1] !== this.row) throw Error("insertBefore lost its sibling");
    document.body.removeChild(sibling);
    if (document.body.childNodes.length !== 1) throw Error("removeChild left a hole");
    const first = new MessageChannel();
    const second = new MessageChannel();
    first.port1.onmessage = event => state.a = event.data;
    second.port2.onmessage = event => state.b = event.data;
    first.port2.postMessage(11);
    second.port1.postMessage(23);
    const id = setInterval(() => {
      state.calls++;
      clearInterval(id);
      clearTimeout(later);
      for (let i = 0; i < 64; i++) setTimeout(() => state.nested++, 0);
      setTimeout(() => { this.row.style.background = '#1762e5'; }, 0);
    }, 1);
    const later = setTimeout(() => state.cancelled++, 1);
  },
  stop() { state.stopped = this === module.exports; }
};
