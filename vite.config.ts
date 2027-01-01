import { defineConfig } from 'vite';

// For working on the game: `npm run dev` serves `game.html`, the page it is written in, with its figures and its slices of the world
// from `figures/` and `slopes/` where they lie. (`npm run build` writes the game as GitHub Pages serves it: `play.js`, and `resort.html`, `light.html`, `lyngen/index.html` and `ahr/index.html`, which run it; `index.html`,
// written by hand, offers them.)
export default defineConfig({
  base: './',
  build: { target: 'es2022', chunkSizeWarningLimit: 2000 },
});
