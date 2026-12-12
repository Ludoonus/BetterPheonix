// SPDX-License-Identifier: Apache-2.0
// No external dependencies, account access or network requests.
module.exports = {
  start() {
    const row = document.createElement('div');
    row.style.background = '#263c4b';
    row.style.height = '32px';
    const update = () => {
      const now = new Date();
      const two = n => String(n).padStart(2, '0');
      row.textContent = 'Local time   ' + two(now.getHours()) + ':' + two(now.getMinutes());
    };
    update();
    this.row = row;
    document.body.appendChild(row);
    this.timer = setInterval(update, 1000);
  },
  stop() {
    clearInterval(this.timer);
    document.body.removeChild(this.row);
  }
};
