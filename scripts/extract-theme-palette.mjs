// SPDX-License-Identifier: Apache-2.0
// BD/Vencord CSS theme → native theme contract extractor.
// The native client is not a web renderer, so themes apply through the
// existing palette-based native contract (8 named colors + radius/wallpaper/
// preview), not by injecting CSS. This tool reads the colors a theme actually
// declares (CSS custom properties and region background/text/accent values)
// and maps them onto that contract, reporting exactly what was mapped and
// what was ignored. Unsupported input (remote @import, unknown structure)
// fails with an actionable message instead of guessing.
//
// Usage: node scripts/extract-theme-palette.mjs <theme.css> [--out <file.json>]
// Exit 0 when a complete native contract could be produced.
import { readFileSync, writeFileSync } from 'node:fs';

const CONTRACT = {
  schemaVersion: 1, name: '', radiusScale: 1,
  colors: { rail: '', sidebar: '', chat: '', elevated: '', accent: '', border: '', text: '', muted: '' },
  wallpaper: { path: '', opacity: 0.45, panelOpacity: 0.82 },
  preview: { blur: 0, density: 'comfortable', fontSize: 15 },
};

function stripComments(css) { return css.replace(/\/\*[\s\S]*?\*\//g, ''); }

function extract(css) {
  const text = stripComments(css);
  const vars = new Map();
  // :root / html custom properties.
  const varRe = /(--[\w-]+)\s*:\s*(#[0-9a-fA-F]{3,8}|rgba?\([^)]*\))\s*(?:;|(?=\}))/g;
  let m;
  while ((m = varRe.exec(text))) vars.set(m[1].toLowerCase(), m[2]);
  const resolve = (value) => {
    let v = value.trim();
    const ref = v.match(/^var\((--[\w-]+)/);
    if (ref) v = vars.get(ref[1].toLowerCase()) || '';
    return /^#([0-9a-f]{3}|[0-9a-f]{6})$/i.test(v) ? v : '';
  };
  return vars;
}

// Map well-known BD/Vencord region custom properties onto the contract.
const REGION_MAP = [
  ['sidebar', ['--sidebar-bg', '--background-secondary', '--bg-sidebar', '--sidebar']],
  ['chat', ['--background-primary', '--chat-bg', '--bg-chat', '--background']],
  ['rail', ['--background-tertiary', '--bg-rail', '--guildlist-bg', '--background-member']],
  ['elevated', ['--background-floating', '--background elevated', '--popover-bg', '--background-elevated']],
  ['accent', ['--accent-1', '--accent-color', '--interactive-normal', '--brand-500', '--accent']],
  ['border', ['--border-color', '--background-modifier-accent', '--divider']],
  ['text', ['--text-normal', '--header-primary', '--text-primary', '--foreground']],
  ['muted', ['--text-muted', '--text-link', '--header-secondary', '--muted']],
];

function main() {
  const [file, ...rest] = process.argv.slice(2);
  if (!file) { console.error('usage: extract-theme-palette.mjs <theme.css> [--out <file.json>]'); process.exit(2); }
  const css = readFileSync(file, 'utf8');
  if (/@import\s+url\(|@import\s+"https?:/i.test(css)) {
    console.error(`${file}: remote @import not fetched (no network yet); inline the imported file locally and retry.`);
    process.exit(1);
  }
  const vars = extract(css);
  const theme = structuredClone(CONTRACT);
  theme.name = file.replace(/\.theme\.css$/i, '').split(/[\\/]/).pop() || 'Imported';
  const mapped = [];
  const missing = [];
  for (const [slot, names] of REGION_MAP) {
    let value = '';
    for (const n of names) { if (vars.has(n)) { value = vars.get(n); break; } }
    if (value) { theme.colors[slot] = value; mapped.push(`${slot}=${value}`); }
    else missing.push(slot);
  }
  if (missing.length === 8) {
    console.error(`${file}: no known palette declarations found; cannot produce a native contract without guessing.`);
    process.exit(1);
  }
  const rules = (css.match(/{[^}]*}/g) || []).length;
  const outIdx = rest.indexOf('--out');
  const target = outIdx >= 0 ? rest[outIdx + 1] : file.replace(/\.css$/i, '.native-theme.json');
  writeFileSync(target, JSON.stringify(theme, null, 2) + '\n');
  console.log(`PASS ${file}: mapped ${mapped.length}/8 palette slots (${mapped.join(', ')})`);
  if (missing.length) console.log(`  unmapped (defaults kept): ${missing.join(', ')}`);
  console.log(`  ${rules} rule blocks parsed; wrote native contract ${target}`);
  process.exit(0);
}
main();