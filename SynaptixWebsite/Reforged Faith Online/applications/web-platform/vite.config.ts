import type { IncomingMessage, ServerResponse } from 'node:http';
import { defineConfig, type Plugin } from 'vite';
import react from '@vitejs/plugin-react';

function applyStaticAssetCacheHeaders(
  req: IncomingMessage,
  res: ServerResponse,
  next: () => void
): void {
  const rawUrl = req.url ?? '';
  const queryIndex = rawUrl.indexOf('?');
  const urlPath = queryIndex >= 0 ? rawUrl.slice(0, queryIndex) : rawUrl;
  const query = queryIndex >= 0 ? rawUrl.slice(queryIndex) : '';
  if (urlPath.startsWith('/models/')) {
    if (query.includes('?v=') || query.includes('&v=')) {
      res.setHeader('Cache-Control', 'public, max-age=31536000, immutable');
    } else {
      res.setHeader('Cache-Control', 'public, max-age=3600, must-revalidate');
    }
  } else if (urlPath.startsWith('/assets/')) {
    res.setHeader('Cache-Control', 'public, max-age=604800, stale-while-revalidate=86400');
  }
  next();
}

function rfoStaticAssetCachePlugin(): Plugin {
  return {
    name: 'rfo-static-asset-cache-headers',
    configureServer(server) {
      server.middlewares.use(applyStaticAssetCacheHeaders);
    },
    configurePreviewServer(server) {
      server.middlewares.use(applyStaticAssetCacheHeaders);
    },
  };
}

const devHost = process.env.VITE_HOST || '127.0.0.1';

export default defineConfig({
  plugins: [react(), rfoStaticAssetCachePlugin()],
  server: {
    host: devHost,
    port: 5173,
    strictPort: true,
    headers: {
      'X-Content-Type-Options': 'nosniff',
    },
    proxy: {
      '/api': {
        target: 'http://127.0.0.1:4150',
        changeOrigin: true,
      },
    },
  },
  preview: {
    host: devHost,
    port: 5173,
    headers: {
      'X-Content-Type-Options': 'nosniff',
      'X-Frame-Options': 'DENY',
      'Cache-Control': 'public, max-age=0, must-revalidate',
    },
    proxy: {
      '/api': {
        target: 'http://127.0.0.1:4150',
        changeOrigin: true,
      },
    },
  },
  build: {
    outDir: 'dist',
    sourcemap: false,
    modulePreload: {
      resolveDependencies(_filename, deps) {
        return deps.filter(
          (dep) =>
            !/\/(three|postfx|ether-stage|character-viewer)-[^/]+\.js$/i.test(dep) &&
            !/^(assets\/)?(three|postfx|ether-stage|character-viewer)-/i.test(dep),
        );
      },
    },
    rollupOptions: {
      treeshake: {
        moduleSideEffects(id) {
          if (
            id.includes('packages/shared-contracts') ||
            id.includes('packages\\shared-contracts') ||
            id.includes('packages/design-system') ||
            id.includes('packages\\design-system') ||
            id.includes('node_modules/zod') ||
            id.includes('node_modules\\zod')
          ) {
            return false;
          }
          return true;
        },
      },
      output: {
        onlyExplicitManualChunks: true,
        manualChunks(id: string): string | undefined {
          if (id.includes('node_modules/three') || id.includes('node_modules\\three')) {
            return 'three';
          }
          if (
            id.includes('node_modules/postprocessing') ||
            id.includes('node_modules\\postprocessing') ||
            id.includes('node_modules/n8ao') ||
            id.includes('node_modules\\n8ao')
          ) {
            return 'postfx';
          }
          if (
            id.includes('/src/engine-3d/ether-stage/') ||
            id.includes('\\src\\engine-3d\\ether-stage\\')
          ) {
            return 'ether-stage';
          }
          if (
            id.includes('/src/engine-3d/character-viewer/') ||
            id.includes('\\src\\engine-3d\\character-viewer\\')
          ) {
            return 'character-viewer';
          }
          if (
            id.includes('/src/portals/game-control-panel/') ||
            id.includes('\\src\\portals\\game-control-panel\\')
          ) {
            return 'game-cp';
          }
          if (
            id.includes('/src/portals/staff-portal/') ||
            id.includes('\\src\\portals\\staff-portal\\')
          ) {
            return 'staff-portal';
          }
          return undefined;
        },
      },
    },
  },
});
