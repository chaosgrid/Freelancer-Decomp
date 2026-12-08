import { defineConfig } from 'vite';
import { svelte } from '@sveltejs/vite-plugin-svelte';
import { fileURLToPath, URL } from 'node:url';

export default defineConfig({
  base: './',
  plugins: [svelte()],
  resolve: {
    alias: {
      'web-worker': fileURLToPath(new URL('./src/lib/empty-shim.ts', import.meta.url)),
    },
  },
  build: {
    outDir: '../ui',
    emptyOutDir: true,
    copyPublicDir: false,
    sourcemap: false,
    chunkSizeWarningLimit: 1200,
    rollupOptions: {
      output: {
        manualChunks: {
          cytoscape: ['cytoscape', 'cytoscape-elk', 'elkjs'],
          mermaid: ['mermaid'],
          shiki: ['shiki'],
        },
      },
    },
  },
});
