import { lstatSync, readFileSync, readdirSync } from 'node:fs';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';
import type { ThemeManifest } from './src/lib/theme-types.ts';

const root = fileURLToPath(new URL('./public/themes', import.meta.url));
const idPattern = /^[a-z0-9]+(?:-[a-z0-9]+)*$/;
const segment = /^[A-Za-z0-9_-]+(?:\.[A-Za-z0-9_-]+)*$/;

const record = (value: unknown): value is Record<string, unknown> =>
  value !== null && typeof value === 'object' && !Array.isArray(value);
const label = (value: unknown) => typeof value === 'string' && value.trim() && value.length <= 180;

function assertDataFiles(dir: string) {
  for (const entry of readdirSync(dir, { withFileTypes: true })) {
    const path = join(dir, entry.name);
    if (!segment.test(entry.name)) throw new Error(`Invalid theme file name: ${path}`);
    if (entry.isDirectory()) assertDataFiles(path);
    else if (!entry.isFile() || !/\.(json|css|woff2|svg|png|webp|jpe?g|md|txt)$/.test(entry.name)) {
      throw new Error(`Only local theme data files are allowed: ${path}`);
    }
  }
}

export function readThemeCatalog(): ThemeManifest[] {
  const manifests: ThemeManifest[] = [];
  for (const entry of readdirSync(root, { withFileTypes: true })) {
    if (entry.name.startsWith('_') || entry.name.startsWith('.')) continue;
    if (!entry.isDirectory() || !idPattern.test(entry.name)) {
      throw new Error(`Invalid theme folder: ${entry.name}`);
    }
    const dir = join(root, entry.name);
    assertDataFiles(dir);
    const requireFile = (path: unknown, extension: RegExp): string => {
      if (typeof path !== 'string' || !extension.test(path) || !path.split('/').every((part) => segment.test(part))) {
        throw new Error(`Invalid resource path in theme ${entry.name}: ${String(path)}`);
      }
      let resolved = dir;
      const parts = path.split('/');
      for (const [index, part] of parts.entries()) {
        resolved = join(resolved, part);
        const stat = lstatSync(resolved);
        if (!(index === parts.length - 1 ? stat.isFile() : stat.isDirectory())) {
          throw new Error(`Theme resources must be regular files and directories: ${entry.name}/${path}`);
        }
      }
      return resolved;
    };
    const raw: unknown = JSON.parse(readFileSync(requireFile('theme.json', /\.json$/), 'utf8'));
    if (!record(raw) || raw.schema !== 1 || raw.id !== entry.name ||
        typeof raw.version !== 'string' || !/^\d+\.\d+(?:\.\d+)?(?:-[\w.-]+)?$/.test(raw.version) ||
        typeof raw.episode !== 'number' || !Number.isSafeInteger(raw.episode) || raw.episode < 1 ||
        !label(raw.name) || !label(raw.description) ||
        (raw.colorScheme !== 'light' && raw.colorScheme !== 'dark') ||
        !Array.isArray(raw.stylesheets) || raw.stylesheets[0] !== 'tokens.css' ||
        !Array.isArray(raw.fonts) || !record(raw.assets) || !record(raw.features) ||
        !Object.values(raw.features).every((value) => typeof value === 'boolean')) {
      throw new Error(`Invalid schema 1 manifest: ${entry.name}/theme.json`);
    }
    raw.stylesheets.forEach((path) => requireFile(path, /\.css$/));
    for (const font of raw.fonts) {
      if (!record(font) || typeof font.family !== 'string' || !/^[A-Za-z0-9][A-Za-z0-9 -]{0,63}$/.test(font.family) ||
          typeof font.weight !== 'string' || !/^[1-9]00(?: [1-9]00)?$/.test(font.weight) ||
          (font.style !== undefined && font.style !== 'normal' && font.style !== 'italic')) {
        throw new Error(`Invalid font declaration in theme ${entry.name}`);
      }
      requireFile(font.file, /\.woff2$/);
    }
    Object.values(raw.assets).forEach((path) => requireFile(path, /\.(svg|png|webp|jpe?g)$/));
    manifests.push(raw as unknown as ThemeManifest);
  }
  if (!manifests.some(({ id }) => id === 'ether-of-heaven')) throw new Error('Missing default panel theme');
  return manifests.sort((a, b) => a.episode - b.episode || a.name.localeCompare(b.name));
}
