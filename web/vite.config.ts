import { defineConfig } from 'vitest/config';

// GitHub Pages serves the site from /<repo name>/, so production asset paths
// need that prefix. The dev server stays at /.
export default defineConfig(({ command }) => ({
  base: command === 'build' ? '/pico-tennis/' : '/',
  // Three.js alone is ~550 kB minified (~145 kB gzipped); one chunk is fine here
  build: { chunkSizeWarningLimit: 800 },
  test: {
    include: ['test/**/*.test.ts'],
    environment: 'node',
  },
}));
