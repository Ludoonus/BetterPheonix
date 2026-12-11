import test from 'node:test';
import assert from 'node:assert/strict';
import { cloneTheme, validateTheme, compileNativeCss, nativeConfig, PRESETS } from '../src/theme.mjs';

test('every bundled preset validates independently', () => {
  for (const preset of Object.values(PRESETS)) assert.deepEqual(validateTheme(preset), preset);
  const copy = cloneTheme(); copy.colors.accent = '#ffffff';
  assert.notEqual(PRESETS.ember.colors.accent, copy.colors.accent);
});

test('invalid versions, injected colors, paths and nonfinite controls are rejected', () => {
  for (const change of [t => { t.schemaVersion = 2; }, t => { t.colors.accent = '#ffffff; color:red'; }, t => { t.wallpaper.path = 'https://example.com/x.png'; }, t => { t.radiusScale = NaN; }, t => { t.preview.blur = 33; }, t => { t.wallpaper.panelOpacity = -1; }, t => { t.name = 'bad\nname'; }]) {
    const theme = cloneTheme(); change(theme); assert.throws(() => validateTheme(theme));
  }
});

test('native export emits the renderer contract and excludes unsupported preview controls', () => {
  const theme = cloneTheme(); theme.preview.blur = 18; theme.preview.fontSize = 21; theme.preview.density = 'compact';
  const css = compileNativeCss(theme, 'C:\\images\\wall.png');
  assert.match(css, /--bg-primary: #241e27;/);
  assert.match(css, /--accent-color: #f4a77f;/);
  assert.match(css, /--background-image: url\("C:\/images\/wall.png"\);/);
  assert.doesNotMatch(css, /--(?:blur|font-size|density)|font-size:|padding:/);
  assert.equal(nativeConfig(theme).use_sunbird, false);
  assert.equal(nativeConfig(theme).auto_update_sunbird, false);
});

test('theme metadata cannot terminate its CSS comment', () => {
  const theme = cloneTheme(); theme.name = 'test */ :root { evil: yes } /*';
  assert.equal(compileNativeCss(theme).split('*/').length, 2);
});
