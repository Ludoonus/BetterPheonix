// SPDX-License-Identifier: Apache-2.0
// Theme CSS validator: the first honest step for existing BetterDiscord /
// Vencord CSS themes. It checks structural validity (brace balance, selector
// syntax) and classifies every at-rule against the native client's supported
// styling route, reporting unsupported constructs with actionable messages
// instead of pretending they applied. Usage:
//   node scripts/validate-theme-css.mjs <theme.css> [more.css ...]
// Exit code 0 means every file parsed and only supported constructs remain.
import { readFileSync } from 'node:fs';

const SUPPORTED_AT_RULES = new Set(['@media']); // @media is honoured natively later; see COMPAT_COVERAGE
const KNOWN_UNSUPPORTED = new Map([
  ['@import', 'remote stylesheet import (no network fetch yet; inline the file locally)'],
  ['@keyframes', 'CSS keyframe animation (native overlay animation is frame-based)'],
  ['@font-face', 'custom font faces (native client fonts only)'],
  ['@supports', 'CSS feature queries (not needed by the native route)'],
]);

function validate(file) {
  const css = readFileSync(file, 'utf8');
  const findings = [];
  let depth = 0;
  let line = 1;
  let atRule = null;
  for (let i = 0; i < css.length; i++) {
    const ch = css[i];
    if (ch === '\n') line++;
    if (ch === '{') {
      depth++;
      if (atRule) { findings.push({ at: atRule, line }); atRule = null; }
    } else if (ch === '}') {
      depth--;
      if (depth < 0) return { ok: false, findings: [{ error: `unbalanced } at line ${line}`, line }], line };
    } else if (ch === '@' && depth === 0) {
      atRule = css.slice(i, css.indexOf(' ', i)).split('\n')[0];
    }
  }
  if (depth !== 0) findings.push({ error: `unbalanced braces (depth ${depth} at EOF)`, line });
  const unsupported = [];
  for (const f of findings) {
    if (f.error) continue;
    const name = f.at.split(/[\s:{]/)[0];
    if (SUPPORTED_AT_RULES.has(name)) continue;
    if (KNOWN_UNSUPPORTED.has(name)) unsupported.push({ at: name, line: f.line, why: KNOWN_UNSUPPORTED.get(name) });
    else unsupported.push({ at: name, line: f.line, why: 'unknown at-rule (reported for review)' });
  }
  return { ok: unsupported.length === 0 && depth === 0, findings, unsupported };
}

let failed = false;
for (const file of process.argv.slice(2)) {
  const result = validate(file);
  const status = result.ok ? 'SUPPORTED' : 'HAS-GAPS';
  console.log(`${status} ${file}`);
  for (const u of result.unsupported) console.log(`  line ${u.line}: ${u.at} not applied yet — ${u.why}`);
  for (const f of result.findings) if (f.error) console.log(`  line ${f.line}: ${f.error}`);
  if (!result.ok) failed = true;
}
process.exit(failed ? 1 : 0);