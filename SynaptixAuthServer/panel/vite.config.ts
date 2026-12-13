import { defineConfig } from 'vite';
import { svelte } from '@sveltejs/vite-plugin-svelte';
import { readThemeCatalog } from './theme-catalog.ts';

const catalogId = 'virtual:panel-themes';

export default defineConfig({
  plugins: [
    svelte(),
    {
      name: 'synaptix-theme-catalog',
      resolveId: (id) => id === catalogId ? `\0${id}` : undefined,
      load(id) {
        if (id === `\0${catalogId}`) {
          return `export default ${JSON.stringify(readThemeCatalog())};`;
        }
      },
    },
  ],
  clearScreen: false,
  server: {
    host: '127.0.0.1',
    port: 5175,
    strictPort: true,
  },
  build: {
    outDir: 'dist',
    emptyOutDir: true,
  },
});
