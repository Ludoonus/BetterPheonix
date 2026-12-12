/** Renderer-independent BetterPhoenix theme document. No filesystem or browser dependencies. */
export const SCHEMA_VERSION = 1;
export const COLOR_KEYS = ['rail', 'sidebar', 'chat', 'elevated', 'accent', 'border', 'text', 'muted'];
export const CAPABILITIES = Object.freeze({
  native: ['Surface colors', 'Accent and text colors', 'Corner radius scale', 'Local wallpaper', 'Wallpaper opacity', 'Panel opacity'],
  previewOnly: ['Background blur', 'Message density', 'Text size'],
});

const makePreset = (name, colors) => ({
  schemaVersion: SCHEMA_VERSION, name, colors, radiusScale: 1,
  wallpaper: { path: '', opacity: 0.45, panelOpacity: 0.82 },
  preview: { blur: 0, density: 'comfortable', fontSize: 15 },
});

export const PRESETS = Object.freeze({
  ember: makePreset('Ember', { rail: '#151216', sidebar: '#1d1820', chat: '#241e27', elevated: '#302733', accent: '#f4a77f', border: '#443449', text: '#f4eaf0', muted: '#b6a4b4' }),
  midnight: makePreset('Midnight', { rail: '#10131d', sidebar: '#171c29', chat: '#1c2233', elevated: '#293148', accent: '#9bafff', border: '#39435f', text: '#e4e9ff', muted: '#9ba8c8' }),
  moss: makePreset('Moss', { rail: '#111915', sidebar: '#18221c', chat: '#202c24', elevated: '#2d3b30', accent: '#b0d6a2', border: '#405747', text: '#edf3e9', muted: '#a5b7a4' }),
});

export function cloneTheme(theme = PRESETS.ember) {
  return JSON.parse(JSON.stringify(theme));
}

function object(value, label) {
  if (!value || typeof value !== 'object' || Array.isArray(value)) throw new Error(`${label} must be an object.`);
}

function number(value, min, max, label) {
  if (typeof value !== 'number' || !Number.isFinite(value) || value < min || value > max) {
    throw new Error(`${label} must be between ${min} and ${max}.`);
  }
  return value;
}

export function validateTheme(input) {
  object(input, 'Theme');
  if (input.schemaVersion !== SCHEMA_VERSION) throw new Error('Unsupported theme version. Expected schemaVersion 1.');
  if (typeof input.name !== 'string' || !input.name.trim() || input.name.length > 80 || /[\x00-\x1f\x7f]/.test(input.name)) {
    throw new Error('Theme name must contain 1–80 printable characters.');
  }
  object(input.colors, 'Colors');
  const colors = {};
  for (const key of COLOR_KEYS) {
    if (typeof input.colors[key] !== 'string' || !/^#[0-9a-f]{6}$/i.test(input.colors[key])) throw new Error(`Color ${key} must be a six-digit hex color.`);
    colors[key] = input.colors[key].toLowerCase();
  }
  object(input.wallpaper, 'Wallpaper');
  const { mode = 'fill', zoom = 1, x = 0.5, y = 0.5 } = input.wallpaper;
  if (!['fit', 'fill'].includes(mode)) throw new Error('Unknown background mode.');
  number(zoom, 1, 4, 'Background zoom');
  number(x, 0, 1, 'Horizontal alignment');
  number(y, 0, 1, 'Vertical alignment');
  const imagePath = input.wallpaper.path;
  if (typeof imagePath !== 'string' || imagePath.length > 2048 || /[\x00-\x1f\x7f]/.test(imagePath) || /^(?:https?:|data:|javascript:|file:)/i.test(imagePath)) {
    throw new Error('Wallpaper path must be a local filename or an empty string.');
  }
  object(input.preview, 'Preview');
  if (!['comfortable', 'compact'].includes(input.preview.density)) throw new Error('Message density must be comfortable or compact.');
  return {
    schemaVersion: SCHEMA_VERSION, name: input.name.trim(), colors,
    radiusScale: number(input.radiusScale, 0, 2, 'Corner radius scale'),
    wallpaper: {
      path: imagePath,
      ...(mode === 'fill' && zoom === 1 && x === 0.5 && y === 0.5 ? {} : { mode, zoom, x, y }),
      opacity: number(input.wallpaper.opacity, 0, 1, 'Wallpaper opacity'),
      panelOpacity: number(input.wallpaper.panelOpacity, 0, 1, 'Panel opacity'),
    },
    preview: {
      blur: number(input.preview.blur, 0, 32, 'Preview blur'),
      density: input.preview.density,
      fontSize: number(input.preview.fontSize, 12, 22, 'Preview text size'),
    },
  };
}

function cssString(value) {
  return '"' + value.replaceAll('\\', '/').replaceAll('"', '\\"').replaceAll('<', '\\3c ').replaceAll('>', '\\3e ') + '"';
}

/** Only emit variables implemented by the pinned Phoenix Themes renderer. */
export function compileNativeCss(input, wallpaperPath = input.wallpaper?.path ?? '') {
  const t = validateTheme(input);
  if (/[\x00-\x1f\x7f]/.test(wallpaperPath)) throw new Error('Invalid wallpaper export path.');
  const mapping = { rail: 'bg-tertiary', sidebar: 'bg-secondary', chat: 'bg-primary', elevated: 'bg-elevated', accent: 'accent-color', border: 'ui-border-color', text: 'text-normal', muted: 'text-muted' };
  const lines = ['/* BetterPhoenix theme format v1', `   @name ${t.name.replaceAll('*/', '* /')}`, '   Preview blur, density and text size are intentionally excluded.', '*/', ':root {'];
  for (const key of COLOR_KEYS) lines.push(`  --${mapping[key]}: ${t.colors[key]};`);
  lines.push(`  --radius-scale: ${t.radiusScale};`, `  --background-opacity: ${t.wallpaper.opacity};`, `  --panel-opacity: ${t.wallpaper.panelOpacity};`);
  if (wallpaperPath) lines.push(`  --background-image: url(${cssString(wallpaperPath)});`);
  return lines.concat('}', '').join('\n');
}

export function nativeConfig(input, wallpaperPath = input.wallpaper?.path ?? '') {
  const t = validateTheme(input);
  return {
    active_theme: 'betterphoenix.theme.css',
    wallpaper_file: wallpaperPath,
    wallpaper_opacity: t.wallpaper.opacity,
    ...(t.wallpaper.mode ? {
      wallpaper_fit: t.wallpaper.mode === 'fit',
      wallpaper_zoom: t.wallpaper.zoom,
      wallpaper_x: t.wallpaper.x,
      wallpaper_y: t.wallpaper.y,
    } : {}),
    panel_opacity: t.wallpaper.panelOpacity,
    use_sunbird: false,
    auto_update_sunbird: false,
  };
}
