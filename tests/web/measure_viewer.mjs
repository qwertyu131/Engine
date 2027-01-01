// How long the browser viewer keeps the page waiting while it loads a model (plan F10 Task 16). Not a test: the numbers are in
// docs/web.md.
//
//   ENG_WEB_SITE=build/web-webgpu/site node tests/web/measure_viewer.mjs [<model below Models>] [<runs>]
//
// One line of JSON per run: the browser, its mode and the graphics device (a software renderer is an error); the milliseconds
// from the start of a page to the running program, from that of a second page to the model on the screen, the longest webFrame
// call, and the longest time without an answer of the page (the largest gap between two animation frames). Every run has a new
// Firefox: no program is in a cache of the process.
import { BACKEND, Viewer } from './viewer_page.mjs';

const model = process.argv[2] ?? 'ABeautifulGame/glTF/ABeautifulGame.gltf';
for (let i = 0; i < Number(process.argv[3] ?? 3); ++i) {
  const v = await Viewer.start();
  try {
    const start = performance.now();
    await v.open(`/?backend=${BACKEND}`);
    await v.until('starts', (s) => s.running, 120);
    const running = performance.now();
    await v.open(`/?backend=${BACKEND}&model=models/${model}`);
    const again = performance.now();
    const s = await v.shows(model.slice(model.lastIndexOf('/') + 1), 600);
    const round = (x) => Math.round(x);
    process.stdout.write(`${JSON.stringify({ ...v.hardware, adapter: s.adapter, model: s.model, startMs: round(running - start), shownMs: round(performance.now() - again),
      longestFrameMs: round(s.longestFrameMs), longestGapMs: round(s.longestGapMs), error: s.error })}\n`);
  } finally {
    await v.close();
  }
}
