import { defineConfig } from 'vite';
import react from '@vitejs/plugin-react';
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
// Versions injectées au build depuis package.json et VERSION, pas de littéraux
const appVersion = JSON.parse(
  readFileSync(fileURLToPath(new URL('../package.json', import.meta.url)), 'utf8')).version;
const firmwareVersion = readFileSync(
  fileURLToPath(new URL('../../../VERSION', import.meta.url)), 'utf8').trim();
export default defineConfig({
  plugins: [react()],
  base: './',
  build: {outDir:'../dist', emptyOutDir:true},
  define: {
    __APP_VERSION__: JSON.stringify(appVersion),
    __FIRMWARE_VERSION__: JSON.stringify(firmwareVersion),
  },
});
