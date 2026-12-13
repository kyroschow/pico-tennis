import { defineConfig } from 'vitest/config';

// The remote IMU dashboard: one page (index.html), run locally with `npm run dev`
export default defineConfig({
  test: {
    include: ['test/**/*.test.ts'],
    environment: 'node',
  },
});
