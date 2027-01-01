// The browser viewer in the installed Firefox, for test_viewer.mjs and measure_viewer.mjs (plan F10 Task 16).
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { answerFile, closeFirefox, guard, launchFirefox, serve } from '../../tools/webtest/launch.mjs';
import { SOFTWARE } from '../../tools/webtest/probe.mjs';
import { identify, judge } from '../../tools/webtest/run.mjs';

const HERE = path.dirname(fileURLToPath(import.meta.url));
const REPO = path.join(HERE, '..', '..');
export const WEBTEST = path.join(REPO, 'tools', 'webtest');
const MODE = 'headless-gpu-process';
export const MODELS = path.join(REPO, 'tests', 'assets', 'glTF-Sample-Assets', 'Models');
const SCALE = Number(process.env.ENG_TEST_TIMEOUT_SCALE || 1);

// The site to test: ENG_WEB_SITE (the directory `site` of a web build) and its backend.
export const SITE = process.env.ENG_WEB_SITE;
export const BACKEND = ['webgpu', 'webgl2'].find((b) => SITE && fs.existsSync(path.join(SITE, b, 'viewer.js')));
if (!BACKEND) throw new Error(`ENG_WEB_SITE (${SITE}) is no built site: cmake --build build/web-webgpu --target web_site`);

export const TOUCH = { // what Firefox reports on a phone or a tablet: a coarse pointer without hover, and touch events
  'ui.primaryPointerCapabilities': 1, 'ui.allPointerCapabilities': 1, 'dom.w3c_touch_events.enabled': 1,
};

class LateError extends Error {}

export async function within(seconds, what, promise) {
  let timer;
  const late = new Promise((_, reject) => { timer = setTimeout(() => reject(new LateError(`${what}: not within ${seconds * SCALE} s`)), seconds * 1000 * SCALE); });
  try { return await Promise.race([promise, late]); } finally { clearTimeout(timer); }
}

export class Viewer {
  // One Firefox and one server. Always close(). It fails without a graphics device and with a software renderer; `without`: the
  // browser has no device for BACKEND on purpose. A Firefox that is silent for `patience` seconds (see answers()) is replaced once, and
  // a line says so.
  static async start(options = {}) {
    const { prefs = {}, without = false, routes = {}, patience = 60 } = options;
    const v = new Viewer();
    v.options = options;
    v.server = await serve(SITE, { '/': () => answerFile(SITE, 'index.html'), '/models/': (_, name) => answerFile(MODELS, name),
      '/identity.html': () => ({ type: 'text/html', body: '' }), '/harness.js': () => answerFile(WEBTEST, 'harness.js'), ...routes });
    try {
      for (let again = false; ; again = true) {
        v.firefox = await launchFirefox({ mode: MODE, prefs });
        const call = guard(v.firefox.browser, 'the test');
        v.guarded = (promise) => within(300, 'an answer of the page', call(promise, new Promise(() => {})));
        try {
          if (!without) await v.identify(patience);
          return v;
        } catch (e) {
          if (again || !(e instanceof LateError)) throw e;
          console.log(`web: ${e.message}; a second Firefox is started`);
          await closeFirefox(v.firefox.browser);
          v.firefox = v.page = null;
        }
      }
    } catch (e) {
      await v.close();
      throw e;
    }
  }
  async close() {
    if (this.firefox) await closeFirefox(this.firefox.browser);
    await this.server.close();
  }
  // While other processes load the GPU, the GPU process of Firefox 162 can end in a deadlock in the D3D12 driver (nvwgf2umx.dll
  // 32.0.16.2140: the thread "CanvasRenderer" against two "D3D Background Thread"). Then no page of it gets an adapter any more, and a
  // new WebGL2 context stops its page. false: this browser is in that state, asked from a page without the viewer.
  async answers() {
    if (BACKEND !== 'webgpu' || this.options.without) return true;
    try {
      await this.identify(this.options.patience ?? 60);
      return true;
    } catch (e) {
      if (e instanceof LateError) return false;
      throw e;
    }
  }
  // this.hardware: what the numbers and the results of this browser stand for. One line of it is printed.
  async identify(patience) {
    await this.open('/identity.html');
    const { firefox, mode, backend, renderer, isFallbackAdapter } =
      await within(patience, 'the report of the browser', this.guarded(identify(this.page, this.firefox, MODE, BACKEND)));
    this.hardware = { firefox, mode, backend, renderer, isFallbackAdapter };
    console.log(`web: ${JSON.stringify(this.hardware)}`);
    const reason = judge(BACKEND, this.hardware) ?? (SOFTWARE.test(renderer) ? `software renderer: ${renderer}` : null);
    if (reason) throw new Error(`no hardware adapter for ${BACKEND}: ${reason}`);
  }

  // A new page; the old one is closed. `before`: a function that runs in the page before its scripts.
  async open(address, { width = 1280, height = 800, before } = {}) {
    await this.page?.close();
    const page = await this.firefox.browser.newPage();
    this.page = page;
    this.console = [];
    page.on('console', (m) => this.console.push(`${m.type()}: ${m.text()}`));
    page.on('pageerror', (e) => this.console.push(`pageerror: ${e.message}`));
    await page.setViewport({ width, height });
    if (before) await page.evaluateOnNewDocument(before);
    await page.goto(this.server.url + address, { waitUntil: 'load', timeout: 60000 * SCALE });
  }
  eval(f, ...args) { return this.guarded(this.page.evaluate(f, ...args)); }
  status() { return this.eval(() => globalThis.viewer?.status() ?? {}); }

  // The status once `f` accepts it.
  async until(what, f, seconds = 60) {
    const end = Date.now() + seconds * 1000 * SCALE;
    for (;;) {
      const s = await this.status();
      if (f(s)) return s;
      if (Date.now() > end) throw new Error(`${what}: not within ${seconds * SCALE} s; status ${JSON.stringify(s)}\n${this.console.slice(-20).join('\n')}`);
      await new Promise((resolve) => { setTimeout(resolve, 50); });
    }
  }
  // The status after `n` more turns of the page's loop: the program has read every event that was sent before, and has drawn it.
  async turns(n = 3) {
    const { turns } = await this.status();
    return this.until(`${n} turns`, (s) => s.turns >= turns + n);
  }
  // The same, once the camera stands still: a gesture is several events.
  settled(what, f) {
    let last;
    return this.until(what, (s) => {
      const now = JSON.stringify(s.camera), still = now === last;
      last = now;
      return still && f(s);
    });
  }
  // The status once no frame came for half a second: the picture is ready and on the screen.
  still(what = 'stands still') {
    let last = -1, same = 0;
    return this.until(what, (s) => {
      same = s.frames > 0 && s.frames === last ? same + 1 : 0;
      last = s.frames;
      return same >= 10;
    });
  }
  shows(model, seconds = 240) {
    return this.until(`shows ${model}`, (s) => {
      if (/^The viewer has stopped/.test(s.error ?? '')) throw new Error(s.error);
      return s.model === model && !s.loading && !s.queued && s.frames > 0;
    }, seconds);
  }
  idle(seconds = 240) { return this.until('is idle', (s) => s.running && !s.loading && !s.queued, seconds); }

  // Files of the sample models ([path below Models]), dropped under their plain names, or with their paths below `folder`.
  drop(names, texts = {}) {
    return this.eval(async (list, extra) => {
      const data = new DataTransfer();
      for (const name of list) {
        const blob = await (await fetch(`/models/${name}`)).blob();
        data.items.add(new File([blob], name.slice(name.lastIndexOf('/') + 1)));
      }
      for (const [name, text] of Object.entries(extra)) data.items.add(new File([text], name));
      document.getElementById('canvas').dispatchEvent(new DragEvent('drop', { dataTransfer: data, bubbles: true, cancelable: true }));
    }, names, texts);
  }

  // The viewport that gives the canvas this size.
  async resize(width, height) {
    await this.page.setViewport({ width, height });
    let got;
    for (let i = 0; i < 3; ++i) { // the tool bar has its place above or beside the canvas
      got = await this.box('canvas');
      const view = await this.eval(() => [innerWidth, innerHeight]);
      await this.page.setViewport({ width: view[0] + width - got.width, height: view[1] + height - got.height });
      got = await this.box('canvas');
    }
    if (got.width !== width || got.height !== height) throw new Error(`the canvas has ${got.width}x${got.height}, not ${width}x${height}`);
  }
  box(id) { return this.eval((i) => { const { x, y, width, height } = document.getElementById(i).getBoundingClientRect(); return { x, y, width, height }; }, id); }
  text(id) { return this.eval((i) => { const e = document.getElementById(i); return e.closest('[hidden]') ? null : e.textContent.trim(); }, id); }

  // The canvas: { mean, spread } of its luminance (0..255), and 64 x 64 values of it for difference(). `file`: its name in ENG_WEB_SHOTS.
  async picture(file) {
    const box = await this.box('canvas');
    const png = await this.guarded(this.page.screenshot({ clip: box, encoding: 'base64' }));
    if (file && process.env.ENG_WEB_SHOTS) {
      fs.mkdirSync(process.env.ENG_WEB_SHOTS, { recursive: true });
      await this.page.screenshot({ path: path.join(process.env.ENG_WEB_SHOTS, `${BACKEND}-${file}.png`) });
    }
    return this.eval(async (data) => {
      const image = await createImageBitmap(await (await fetch(`data:image/png;base64,${data}`)).blob());
      const context = new OffscreenCanvas(64, 64).getContext('2d');
      context.drawImage(image, 0, 0, 64, 64);
      const px = context.getImageData(0, 0, 64, 64).data;
      const light = Array.from({ length: 4096 }, (_, i) => 0.2126 * px[4 * i] + 0.7152 * px[4 * i + 1] + 0.0722 * px[4 * i + 2]);
      const mean = light.reduce((a, b) => a + b) / light.length;
      return { mean, spread: Math.sqrt(light.reduce((a, b) => a + (b - mean) ** 2, 0) / light.length), light };
    }, png);
  }
}

export const difference = (a, b) => a.light.reduce((sum, v, i) => sum + Math.abs(v - b.light[i]), 0) / a.light.length;
