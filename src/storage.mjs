import { mkdir, readFile, writeFile, rename, copyFile, realpath, stat } from 'node:fs/promises';
import path from 'node:path';
import { randomUUID } from 'node:crypto';
import { cloneTheme, compileNativeCss, nativeConfig, validateTheme } from './theme.mjs';

export async function writeAtomic(filename, data) {
  await mkdir(path.dirname(filename), { recursive: true });
  const temp = `${filename}.${randomUUID()}.tmp`;
  try {
    await writeFile(temp, data);
    await rename(temp, filename);
  } catch (error) {
    const { rm } = await import('node:fs/promises');
    await rm(temp, { force: true });
    throw error;
  }
}

export const json = value => JSON.stringify(value, null, 2) + '\n';

export async function loadTheme(root) {
  try {
    return validateTheme(JSON.parse(await readFile(path.join(root, '.local/theme.json'), 'utf8')));
  } catch (error) {
    if (error.code === 'ENOENT') return cloneTheme();
    throw new Error(`Saved theme could not be loaded: ${error.message}`);
  }
}

/** Imported wallpapers must be a stored project asset, including after symlink resolution. */
export async function resolveAsset(root, assetPath) {
  if (!assetPath) return '';
  if (!/^assets\/[a-f0-9]{64}\.(png|jpg|webp|bmp)$/.test(assetPath)) throw new Error('Choose a wallpaper through the image picker first.');
  const assetRoot = await realpath(path.join(root, '.local/assets'));
  const resolved = await realpath(path.join(root, '.local', assetPath));
  if (path.dirname(resolved).toLowerCase() !== assetRoot.toLowerCase() || !(await stat(resolved)).isFile()) throw new Error('Wallpaper must stay inside the project asset directory.');
  return resolved;
}

export async function saveTheme(root, input) {
  const theme = validateTheme(input);
  const wallpaper = await resolveAsset(root, theme.wallpaper.path);
  const native = path.join(root, '.local/native');
  const revision = randomUUID();
  // Publish the complete theme before switching config to it. The renderer reloads files live.
  await writeAtomic(path.join(native, 'themes/betterphoenix.theme.css'), compileNativeCss(theme, wallpaper));
  await writeAtomic(path.join(native, 'config.json'), json({ ...nativeConfig(theme, wallpaper), betterphoenix_revision: revision }));
  await writeAtomic(path.join(root, '.local/theme.json'), json(theme));
  return theme;
}

export async function exportTheme(root, input) {
  const theme = validateTheme(input);
  const wallpaper = await resolveAsset(root, theme.wallpaper.path);
  const output = path.join(root, 'exports');
  await mkdir(path.join(output, 'themes'), { recursive: true });
  let relativeWallpaper = '';
  if (wallpaper) {
    relativeWallpaper = `./wallpaper${path.extname(wallpaper)}`;
    await copyFile(wallpaper, path.join(output, 'themes', relativeWallpaper));
  }
  await writeAtomic(path.join(output, 'themes/betterphoenix.theme.css'), compileNativeCss(theme, relativeWallpaper));
  // In an exported bundle the CSS owns the portable image path; don't override it in config.
  await writeAtomic(path.join(output, 'config.json'), json(nativeConfig(theme, '')));
  await writeAtomic(path.join(output, 'betterphoenix.theme.json'), json(theme));
  return { directory: output, css: path.join(output, 'themes/betterphoenix.theme.css') };
}
