import { defineConfig } from 'vite';

export default defineConfig({
  root: 'src/web',
  build: {
    outDir: '../../dist',
    emptyOutDir: false,
    minify: 'oxc',
    minifyHTML: true,
  }
});
