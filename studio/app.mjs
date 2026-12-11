import { COLOR_KEYS, PRESETS, cloneTheme, validateTheme } from '/theme.mjs';

const $ = id => document.getElementById(id);
const token = document.querySelector('meta[name="betterpheonix-token"]').content;
const names = { rail: 'Server rail', sidebar: 'Sidebar', chat: 'Chat', elevated: 'Cards', accent: 'Accent', border: 'Borders', text: 'Text', muted: 'Muted text' };
let theme = cloneTheme();
let savedFingerprint = '';
let busy = false;
const fingerprint = () => JSON.stringify(theme);

function status(message, type = '') {
  $('status').textContent = message;
  $('status-dot').className = `status-dot ${type}`;
}
function dirty() {
  if (fingerprint() !== savedFingerprint) status('Unsaved changes · preview updated', 'unsaved');
  else status('Theme saved locally');
}
async function api(route, { method = 'GET', value, body } = {}) {
  const response = await fetch(route, {
    method, headers: { 'X-BetterPheonix-Token': token, ...(value !== undefined ? { 'Content-Type': 'application/json' } : {}) },
    body: value !== undefined ? JSON.stringify(value) : body,
  });
  const data = await response.json();
  if (!response.ok) throw new Error(data.error ?? 'Request failed.');
  return data;
}
async function action(fn) {
  if (busy) return;
  busy = true;
  document.querySelectorAll('.actions button').forEach(button => { button.disabled = true; });
  try { await fn(); } catch (error) { status(error.message, 'error'); }
  finally { busy = false; document.querySelectorAll('.actions button').forEach(button => { button.disabled = false; }); }
}

function renderPreview() {
  const preview = $('preview');
  for (const key of COLOR_KEYS) preview.style.setProperty(`--${key}`, theme.colors[key]);
  preview.style.setProperty('--round', `${theme.radiusScale * 10}px`);
  preview.style.setProperty('--font-size', `${theme.preview.fontSize}px`);
  preview.style.setProperty('--message-gap', theme.preview.density === 'compact' ? '10px' : '22px');
  preview.style.setProperty('--image-opacity', theme.wallpaper.opacity);
  preview.style.setProperty('--panel-alpha', theme.wallpaper.path ? theme.wallpaper.panelOpacity : 1);
  preview.style.setProperty('--image-blur', `${theme.preview.blur}px`);
  const image = theme.wallpaper.path ? `/wallpaper/${theme.wallpaper.path.split('/').pop()}` : '';
  $('wallpaper-layer').style.backgroundImage = image ? `url("${image}")` : 'none';
  for (const key of COLOR_KEYS) $(`hex-${key}`).textContent = theme.colors[key];
  $('opacity-value').textContent = `${Math.round(theme.wallpaper.opacity * 100)}%`;
  $('panel-opacity-value').textContent = `${Math.round(theme.wallpaper.panelOpacity * 100)}%`;
  $('radius-value').textContent = `${theme.radiusScale.toFixed(2)}×`;
  $('blur-value').textContent = `${theme.preview.blur}px`;
  $('font-size-value').textContent = `${theme.preview.fontSize}px`;
  for (const [key, preset] of Object.entries(PRESETS)) $(`preset-${key}`).setAttribute('aria-pressed', String(COLOR_KEYS.every(color => preset.colors[color] === theme.colors[color])));
}

function renderControls() {
  $('theme-name').value = theme.name;
  for (const key of COLOR_KEYS) $(`color-${key}`).value = theme.colors[key];
  $('opacity').value = theme.wallpaper.opacity;
  $('panel-opacity').value = theme.wallpaper.panelOpacity;
  $('radius').value = theme.radiusScale;
  $('blur').value = theme.preview.blur;
  $('font-size').value = theme.preview.fontSize;
  $('density').value = theme.preview.density;
  renderPreview();
}

for (const [key, preset] of Object.entries(PRESETS)) {
  const button = document.createElement('button');
  button.type = 'button'; button.className = 'preset'; button.id = `preset-${key}`;
  const swatches = document.createElement('span'); swatches.className = 'preset-swatches'; swatches.setAttribute('aria-hidden', 'true');
  for (const color of ['rail', 'sidebar', 'accent']) { const swatch = document.createElement('i'); swatch.style.background = preset.colors[color]; swatches.append(swatch); }
  button.append(swatches, document.createTextNode(preset.name));
  button.addEventListener('click', () => { theme = { ...cloneTheme(preset), wallpaper: { ...theme.wallpaper } }; renderControls(); dirty(); });
  $('presets').append(button);
}
for (const key of COLOR_KEYS) {
  const label = document.createElement('label'); label.className = 'color-field';
  const input = document.createElement('input'); input.type = 'color'; input.id = `color-${key}`; input.setAttribute('aria-label', names[key]);
  const text = document.createElement('span'); const name = document.createElement('strong'); name.textContent = names[key];
  const hex = document.createElement('small'); hex.id = `hex-${key}`; text.append(name, hex); label.append(input, text); $('colors').append(label);
  input.addEventListener('input', () => { theme.colors[key] = input.value; renderPreview(); dirty(); });
}
$('theme-name').addEventListener('input', event => { theme.name = event.target.value; dirty(); });
for (const [id, group, key] of [['opacity','wallpaper','opacity'], ['panel-opacity','wallpaper','panelOpacity'], ['blur','preview','blur'], ['font-size','preview','fontSize']]) {
  $(id).addEventListener('input', event => { theme[group][key] = Number(event.target.value); renderPreview(); dirty(); });
}
$('radius').addEventListener('input', event => { theme.radiusScale = Number(event.target.value); renderPreview(); dirty(); });
$('density').addEventListener('change', event => { theme.preview.density = event.target.value; renderPreview(); dirty(); });
$('clear-wallpaper').addEventListener('click', () => { theme.wallpaper.path = ''; $('wallpaper').value = ''; renderPreview(); dirty(); });
$('choose-wallpaper').addEventListener('click', () => $('wallpaper').click());
$('wallpaper').addEventListener('change', event => action(async () => {
  const file = event.target.files[0];
  if (!file) return;
  if (file.size > 20 * 1024 * 1024) throw new Error('Choose an image smaller than 20 MB.');
  status('Adding your background…');
  const asset = await api('/api/wallpaper', { method: 'POST', body: file });
  theme.wallpaper.path = asset.path;
  renderPreview(); dirty();
  event.target.value = '';
}));
$('reset').addEventListener('click', () => { theme = cloneTheme(); renderControls(); dirty(); });
$('save').addEventListener('click', () => action(async () => {
  const snapshot = validateTheme(theme);
  await api('/api/theme', { method: 'PUT', value: snapshot });
  savedFingerprint = JSON.stringify(snapshot);
  if (fingerprint() === savedFingerprint) status('Saved locally · native theme prepared'); else dirty();
}));
$('export-native').addEventListener('click', () => action(async () => {
  const result = await api('/api/export', { method: 'POST', value: validateTheme(theme) });
  status(`Native bundle written to ${result.directory}`);
}));
$('export-json').addEventListener('click', () => action(async () => {
  const data = validateTheme(theme);
  const url = URL.createObjectURL(new Blob([JSON.stringify(data, null, 2) + '\n'], { type: 'application/json' }));
  const link = document.createElement('a'); link.href = url; link.download = 'betterpheonix.theme.json'; link.click();
  setTimeout(() => URL.revokeObjectURL(url), 1000);
  status('Theme JSON downloaded · background images stay in this project');
}));
$('import').addEventListener('click', () => $('import-file').click());
$('import-file').addEventListener('change', event => action(async () => {
  const file = event.target.files[0]; if (!file) return;
  if (file.size > 64 * 1024) throw new Error('Theme JSON must be smaller than 64 KB.');
  const imported = validateTheme(JSON.parse(await file.text()));
  let missingWallpaper = false;
  if (imported.wallpaper.path) {
    const isLocalAsset = /^assets\/[a-f0-9]{64}\.(png|jpg|webp|bmp)$/.test(imported.wallpaper.path);
    const response = isLocalAsset ? await fetch(`/wallpaper/${imported.wallpaper.path.split('/').pop()}`) : null;
    if (!response?.ok) { imported.wallpaper.path = ''; missingWallpaper = true; }
  }
  theme = imported; renderControls(); dirty();
  if (missingWallpaper) status('Theme imported · choose its background image again', 'unsaved');
  event.target.value = '';
}));
$('inspect').addEventListener('click', () => action(async () => {
  $('inspect').disabled = true;
  try {
    const report = await api('/api/inspect');
    const native = report.candidates.filter(candidate => candidate.kind === 'native-candidate');
    $('inspection').hidden = false;
    $('inspection').textContent = native.length ? native.map(c => `${c.path}\n${c.machine} · ${c.sha256}\nCandidate only; runtime support still needs verification.`).join('\n\n') : 'No native Phoenix executable found in the standard Discord folders.\nYour mobile switch does not establish desktop availability.\nWhen desktop Phoenix is available, enable it in Discord and scan again.\nAn executable in another location can be inspected through the CLI.';
    if (report.errors.length) $('inspection').textContent += `\n\nInspection warnings: ${report.errors.map(e => e.message).join('; ')}`;
    status('Client inventory saved locally');
  } finally { $('inspect').disabled = false; }
}));
window.addEventListener('beforeunload', event => { if (savedFingerprint && fingerprint() !== savedFingerprint) { event.preventDefault(); event.returnValue = ''; } });

try {
  const state = await api('/api/state');
  theme = validateTheme(state.theme); savedFingerprint = fingerprint(); renderControls();
  $('runtime-state').textContent = state.runtimeObservation?.paletteVerified ? 'Your first Phoenix theme is working.' : state.runtimeBuilt ? 'Native renderer built. Full UI check pending.' : 'Your native theme starts here.';
  $('runtime-description').textContent = state.runtimeObservation?.paletteVerified ? 'Ember colors were verified in your native Phoenix client. Save updates the theme while that client is running. Wallpaper appearance and broader screens need further checks.' : 'Save prepares your colors and background for Windows Phoenix. Desktop Phoenix must be available before we can verify it inside Discord.';
  status('Ready · changes stay on this computer');
} catch (error) { renderControls(); status(error.message, 'error'); }
