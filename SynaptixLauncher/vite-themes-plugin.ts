// Dev/browser-preview only. Serves ./themes at /themes/<id>/... and a directory
// listing at /themes/index.json. Inside Tauri the same URLs are answered by the
// `theme` protocol handler in Rust, which validates the pack first.
import { existsSync, readdirSync, readFileSync, statSync } from 'node:fs';
import { extname, join, normalize, sep } from 'node:path';
import type { Plugin } from 'vite';

const MIME: Record<string, string> = {
  '.css': 'text/css', '.json': 'application/json', '.woff2': 'font/woff2',
  '.png': 'image/png', '.jpg': 'image/jpeg', '.webp': 'image/webp',
  '.svg': 'image/svg+xml', '.ogg': 'audio/ogg', '.mp3': 'audio/mpeg',
  '.wav': 'audio/wav', '.webm': 'video/webm', '.txt': 'text/plain',
};

export function themesPlugin(projectRoot: string): Plugin {
  const themesDir = join(projectRoot, 'themes');
  const handler = (req: any, res: any, next: () => void) => {
    const url = decodeURIComponent((req.url ?? '').split('?')[0]);
    if (!url.startsWith('/themes/')) return next();
    const rel = url.slice('/themes/'.length);
    if (rel === 'index.json') {
      const ids = existsSync(themesDir)
        ? readdirSync(themesDir).filter((d) => !d.startsWith('_') && existsSync(join(themesDir, d, 'theme.json')))
        : [];
      res.setHeader('content-type', 'application/json');
      return res.end(JSON.stringify(ids));
    }
    const file = normalize(join(themesDir, rel));
    if (!file.startsWith(themesDir + sep) || !existsSync(file) || !statSync(file).isFile()) {
      res.statusCode = 404;
      return res.end('not found');
    }
    res.setHeader('content-type', MIME[extname(file).toLowerCase()] ?? 'application/octet-stream');
    res.end(readFileSync(file));
  };
  return {
    name: 'synaptix-themes',
    configureServer: (s) => void s.middlewares.use(handler),
    configurePreviewServer: (s) => void s.middlewares.use(handler),
  };
}
