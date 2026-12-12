// SPDX-License-Identifier: Apache-2.0
import test from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { runInNewContext } from 'node:vm';

const file = relative => readFile(new URL('../' + relative, import.meta.url), 'utf8');
const base = 'native/plugins/compat/';
const fileContents = await file(base + 'panel_motion.inc');
const layout = (await file(base + 'panel_layout.inc')).replace('#include "panel_motion.inc"',
  () => fileContents);
function source(text) {
  return [...text.matchAll(/R"(\w+)\(([\s\S]*?)\)\1"/g)].map(m => m[2]).join('');
}
const upstream = 'plugins/spotify-controls-js/upstream/';
const player = await file(upstream + 'spotifyStyles.css');
const controls = await file(upstream + 'hoverOnly.css');

function create(css, props = {}, children = []) {
  const target = { tagName: 'DIV', ...props, childNodes: children };
  for (const child of children) child.parentNode = target;
  const body = { tagName: 'BODY', childNodes: [target] };
  target.parentNode = body;
  const document = { body, head: { childNodes: [{ tagName: 'STYLE', textContent: css }] } };
  const renderer = runInNewContext(source(layout), { document }, { timeout: 1000 });
  return {
    paint(time, reduced = false) { return renderer.paint(320, false, '', time, reduced); },
    hover(on, y = 15) { renderer.event(on ? 15 : -1, on ? y : -1, 'hover'); }
  };
}

test('the original managed stylesheet animates row height and only fades on entry', () => {
  const row = { tagName: 'DIV', className: 'vc-spotify-button-row', style: { background: '#ff0000' } };
  const panel = create(player + '\n' + controls, { id: 'vc-spotify-player' }, [row]);
  const start = panel.paint(0)[0];
  panel.hover(true);
  assert.equal(panel.paint(50)[0], start);
  const middle = panel.paint(150);
  const fill = middle[1].find(op => op[0] === 0 && (op[5] & 0xffffff) === 0xff0000);
  // The default CSS ease curve is at 80.24% halfway through the duration.
  assert.ok(Math.abs(fill[4] - 25.68) < 0.05);
  assert.equal(fill[5] >>> 24, 205);
  assert.equal(middle[3], 1);
  const end = panel.paint(250);
  assert.equal(end[0], start + 32);
  assert.equal(end[3], 0);
  panel.hover(false);
  panel.paint(300);
  const leaving = panel.paint(400);
  assert.ok(leaving[0] > start && leaving[0] < end[0]);
  assert.ok(!leaving[1].some(op => (op[5] & 0xffffff) === 0xff0000));
  assert.equal(panel.paint(500)[0], start);
});

test('a delayed transition reverses from its current value and stops on reduced motion', () => {
  const panel = create('div {height:40px;transition:height 400ms linear 50ms} div:hover {height:120px}');
  assert.equal(panel.paint(100)[0], 40);
  panel.hover(true);
  assert.equal(panel.paint(120)[0], 40);
  assert.equal(panel.paint(160)[0], 40);
  for (let i = 0; i < 20; i++) assert.equal(panel.paint(270)[0], 60);
  panel.hover(false);
  assert.equal(panel.paint(270)[0], 60);
  assert.equal(panel.paint(370)[0], 50);
  assert.equal(panel.paint(420)[3], 0);
  panel.hover(true);
  panel.paint(450);
  const snap = panel.paint(500, true);
  assert.equal(snap[0], 120);
  assert.equal(snap[3], 0);
  assert.equal(panel.paint(520)[3], 0);
});

test('a link underlines on hover and the original cover filter interpolates', () => {
  const link = create(player, { id: 'vc-spotify-song-title', props: { role: 'link' }, textContent: 'Title' });
  assert.equal(link.paint(0)[1][0][11], 0);
  link.hover(true);
  assert.equal(link.paint(1)[1][0][11], 1);
  const cover = create(player, { tagName: 'IMG', id: 'vc-spotify-album-image',
    style: { height: '40px' }, props: { src: 'betterphoenix:media/cover' } });
  assert.equal(cover.paint(0)[1][0][7], 1);
  cover.hover(true);
  cover.paint(50);
  assert.ok(Math.abs(cover.paint(150)[1][0][7] - 1.1605) < 0.001);
  assert.equal(cover.paint(250)[1][0][7], 1.2);
  cover.hover(false);
  assert.equal(cover.paint(300, true)[1][0][7], 1);
});

test('nested titles inherit, suppress, refresh and disappear without making text a button', () => {
  const child = { tagName: 'SPAN', title: '', textContent: 'Short' };
  const panel = create('', { title: 'Long parent title' }, [child]);
  const before = panel.paint(0);
  assert.equal(before[4], undefined);
  assert.ok(before[2].every(region => !region[5]), 'passive labels should have no tab stop');
  panel.hover(true);
  assert.equal(panel.paint(10)[4], undefined, 'empty title suppresses the parent');
  delete child.title;
  assert.equal(panel.paint(20)[4][4], 'Long parent title');
  child.title = 'Changed & updated';
  assert.equal(panel.paint(30)[4][4], child.title);
  child.title = 'A'.repeat(2000);
  assert.equal(panel.paint(40)[4][4].length, 1024);
  child.hidden = true;
  assert.equal(panel.paint(50)[4], undefined);
  panel.hover(false);
  assert.equal(panel.paint(60)[4], undefined);
});

test('moving within a group sends one enter and leave to the parent', () => {
  const events = [];
  const props = name => ({
    onMouseEnter: e => events.push(name + ':' + e.type),
    onMouseLeave: e => events.push(name + ':' + e.type)
  });
  const panel = create('', { props: props('parent') }, [
    { tagName: 'DIV', textContent: 'First', props: props('one') },
    { tagName: 'DIV', textContent: 'Second', props: props('two') }
  ]);
  panel.paint(0);
  panel.hover(true);
  panel.hover(true);
  panel.hover(true, 32);
  panel.hover(false);
  assert.deepEqual(events, ['parent:mouseenter', 'one:mouseenter', 'one:mouseleave',
    'two:mouseenter', 'two:mouseleave', 'parent:mouseleave']);
});
