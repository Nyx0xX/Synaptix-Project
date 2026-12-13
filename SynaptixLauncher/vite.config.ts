import { defineConfig } from 'vite';
import { svelte } from '@sveltejs/vite-plugin-svelte';
import { fileURLToPath } from 'node:url';
import { themesPlugin } from './vite-themes-plugin.ts';

const root = fileURLToPath(new URL('.', import.meta.url));

export default defineConfig({
  plugins: [svelte(), themesPlugin(root)],
  clearScreen: false,
  server: { host: '127.0.0.1', port: 5174, strictPort: true },
  resolve: { alias: { $lib: fileURLToPath(new URL('./src', import.meta.url)) } },
  build: { target: 'chrome110', outDir: 'dist', emptyOutDir: true },
});
