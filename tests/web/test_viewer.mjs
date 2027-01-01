// The browser viewer (apps/web) in the installed Firefox, as a user has it (plan F10 Task 16):
//
//   set ENG_WEB_SITE=build/web-webgpu/site
//   python scripts/run_medium.py --timeout 3600 --temp build/f10/tmp -- node --test tests/web/test_viewer.mjs
//
// The backend is the one of the site. A missing site, Puppeteer, Firefox or graphics device fails: nothing is skipped.
// ENG_WEB_SHOTS: a directory for screenshots to look at. The backend checks (r.Viewer.Validation) are on in every test but those
// of a lost device.
import assert from 'node:assert/strict';
import path from 'node:path';
import { after, before, describe, test } from 'node:test';
import { SOFTWARE } from '../../tools/webtest/probe.mjs';
import { answerFile } from '../../tools/webtest/launch.mjs';
import { BACKEND, difference, MODELS, TOUCH, Viewer, WEBTEST } from './viewer_page.mjs';

const OTHER = BACKEND === 'webgpu' ? 'webgl2' : 'webgpu';
const TITLE = { webgpu: 'WebGPU', webgl2: 'WebGL2' };
const START = `/?backend=${BACKEND}&cvar=r.Viewer.Validation=1`;
const HELMET = 'DamagedHelmet/glTF-Binary/DamagedHelmet.glb';
const BOX = ['BoxTextured.gltf', 'BoxTextured0.bin', 'CesiumLogoFlat.png'].map((f) => `BoxTextured/glTF/${f}`);
const CUBE = 'AnimatedMorphCube/glTF-Binary/AnimatedMorphCube.glb'; // animated, and small
const near = (a, b, tolerance = 1e-3) => Math.abs(a - b) <= tolerance;
const clean = (s) => { assert.equal(s.error, null); assert.equal(s.validationMessages, 0); };

// The test of a suite with one Viewer. A test that fails in a Firefox that has stopped answering (Viewer.answers) runs once more in a
// new one, and a line says so; every other failure stays. `get`, `set`: the Viewer of the suite; `ready(v)`: the page that the tests
// of the suite find.
const suite = (options, get, set, ready) => {
  before(async () => { set(await Viewer.start(options)); });
  after(() => get()?.close());
  return (name, f) => test(name, async () => {
    try {
      await f();
    } catch (e) {
      if (await get().answers()) { // from another page
        await ready(get());
        throw e;
      }
      console.log(`web: "${name}" failed in a Firefox that does not answer any more; once more in a new one. ${e.message.split('\n')[0]}`);
      await get().close();
      set(await Viewer.start(options));
      await ready(get());
      await f();
    }
  });
};

describe(`the graphics device of these tests, ${BACKEND}`, () => {
  const refused = (prefs, reason) => assert.rejects(Viewer.start({ prefs }), reason);
  test('none', () => refused(BACKEND === 'webgpu' ? { 'dom.webgpu.enabled': false } : { 'webgl.disabled': true }, /no hardware adapter for/));
  test('a software renderer', () => refused({ 'webgl.angle.force-warp': true }, /software renderer: .*Basic Render/));
  test('a browser that does not answer: a second one takes its place, once', async () => {
    let asked = 0, silent = 1;
    const routes = { '/harness.js': () => (++asked > silent ? answerFile(WEBTEST, 'harness.js') : new Promise(() => {})) };
    const v = await Viewer.start({ routes, patience: 20 });
    try {
      assert.equal(asked, 2);
      assert.equal(await v.answers(), true);
      if (BACKEND === 'webgpu') { // what suite() asks after a failure
        silent = 9;
        assert.equal(await v.answers(), false);
      }
    } finally {
      await v.close();
    }
    asked = 0;
    silent = 2;
    await assert.rejects(Viewer.start({ routes, patience: 20 }), /the report of the browser: not within/);
    assert.equal(asked, 2);
  });
});

describe(`desktop, ${BACKEND}`, () => {
  let v;
  const check = suite({}, () => v, (next) => { v = next; }, async () => {
    await v.open(`${START}&model=models/${HELMET}`);
    await v.shows('DamagedHelmet.glb');
  });
  const canvas = async () => { const b = await v.box('canvas'); return { ...b, cx: b.x + b.width / 2, cy: b.y + b.height / 2 }; };
  const camera = async () => (await v.status()).camera;

  check('?model= shows it, with the panels, and says how the load goes', async () => {
    await v.open(`${START}&model=models/${HELMET}`);
    await v.shows('DamagedHelmet.glb');
    const s = await v.until('draws', (x) => x.frames > 10);
    clean(s);
    assert.equal(s.backend, BACKEND);
    assert.equal(s.tier, BACKEND === 'webgpu' ? 1 : 0);
    assert.ok(s.adapter);
    assert.doesNotMatch(s.adapter, SOFTWARE);
    assert.ok(s.fps > 0);
    assert.ok(s.features.some((f) => f.name === 'core PBR' && f.state === 'on'), JSON.stringify(s.features));
    for (const stage of ['Downloading DamagedHelmet.glb', 'Decoding images', 'Uploading textures', 'Filtering the environment', 'Linking shader programs']) {
      assert.ok(s.stages.includes(stage), `${stage} is not in ${s.stages}`);
    }
    assert.ok(s.panel.open && !s.panel.docked); // a wide window: the ones of the desktop viewer
    assert.equal(await v.text('loading'), null);
    assert.equal(await v.eval(() => document.title), 'DamagedHelmet.glb - glTF viewer');
    await v.still();
    const picture = await v.picture('desktop');
    assert.ok(picture.spread > 20, `spread ${picture.spread}`);
  });

  check('a still picture costs no frames, and a hidden page none at all', async () => {
    const still = await v.still();
    assert.equal((await v.turns(30)).frames, still.frames);
    await v.drop([CUBE]);
    await v.shows('AnimatedMorphCube.glb');
    const moving = (await v.status()).frames;
    await v.until('plays', (s) => s.frames > moving + 5);
    const hide = (hidden) => v.eval((h) => { // headless Firefox does not hide a page
      Object.defineProperty(document, 'hidden', { value: h, configurable: true });
      document.dispatchEvent(new Event('visibilitychange'));
    }, hidden);
    await hide(true);
    const hidden = (await v.until('ends the frame that was on its way', (s) => !s.busy)).frames;
    await new Promise((resolve) => { setTimeout(resolve, 500); });
    assert.equal((await v.status()).frames, hidden);
    await hide(false);
    clean(await v.until('goes on', (s) => s.frames > hidden + 5));
  });

  check('dropped files: a .gltf with its files, a wrong file, a missing one', async () => {
    await v.drop(BOX);
    clean(await v.shows('BoxTextured.gltf'));
    await v.still();
    const box = await v.picture('box');

    await v.drop([], { 'broken.glb': 'this is no model' });
    const s = await v.until('refuses', (x) => x.error, 60);
    assert.match(s.error, /broken\.glb/);
    assert.equal(s.model, 'BoxTextured.gltf'); // the old scene stays
    assert.match(await v.text('message-text'), /broken\.glb/);
    await v.idle();

    await v.drop(BOX.slice(0, 2));
    assert.match((await v.until('misses a file', (x) => /CesiumLogoFlat\.png not found/.test(x.error ?? ''))).error, /^BoxTextured\.gltf: /);
    await v.drop([BOX[2]]);
    await v.until('no model', (x) => /CesiumLogoFlat\.png: not a \.glb/.test(x.error ?? ''));
    await v.page.click('#message-close');
    assert.equal(await v.text('message'), null);
    await v.still();
    const again = await v.picture();
    assert.ok(difference(box, again) < 3, `${difference(box, again)}`);
  });

  check('the file picker and a folder', async () => {
    const input = await v.page.$('#files');
    await input.uploadFile(path.join(MODELS, CUBE));
    clean(await v.shows('AnimatedMorphCube.glb'));
    await v.eval(async (names) => { // what Firefox gives for a chosen folder; Puppeteer cannot choose one
      const input = document.getElementById('directory');
      const files = await Promise.all(names.map(async (name) => {
        const file = new File([await (await fetch(`/models/${name}`)).blob()], name.slice(name.lastIndexOf('/') + 1));
        Object.defineProperty(file, 'webkitRelativePath', { value: name });
        return file;
      }));
      Object.defineProperty(input, 'files', { value: files, configurable: true });
      input.dispatchEvent(new Event('change'));
    }, BOX);
    clean(await v.shows('BoxTextured.gltf'));
  });

  check('resize', async () => {
    const dpr = await v.eval(() => Math.min(devicePixelRatio, 2));
    await v.resize(640, 360);
    const s = await v.until('resizes', (x) => x.size[0] === 640 * dpr);
    assert.deepEqual(s.size, [640 * dpr, 360 * dpr]);
    clean(s);
    assert.ok(s.panel.docked); // too small for the windows
    await v.resize(1200, 700);
    clean(await v.until('resizes', (x) => x.size[0] === 1200 * dpr && !x.panel.docked));
    assert.equal(await v.eval(() => { const c = document.getElementById('canvas'); return c.width; }), 1200 * dpr);
  });

  check('mouse: turn, move, zoom, fit', async () => {
    await v.page.setViewport({ width: 1280, height: 800 });
    await v.idle();
    const { cx, cy } = await canvas();
    const { mouse } = v.page;
    const c0 = await camera();
    await mouse.move(cx, cy);
    await mouse.down();
    await mouse.move(cx + 60, cy + 30, { steps: 4 });
    await mouse.up();
    const c1 = (await v.settled('turns', (s) => !near(s.camera.yaw, c0.yaw, 0.2) && !near(s.camera.pitch, c0.pitch, 0.1))).camera;
    assert.ok(near(c1.distance, c0.distance));
    await mouse.wheel({ deltaY: -200 });
    const c2 = (await v.settled('zooms', (s) => s.camera.distance < c1.distance * 0.9)).camera;
    await mouse.move(cx, cy);
    await mouse.down({ button: 'right' });
    await mouse.move(cx + 50, cy, { steps: 3 });
    await mouse.up({ button: 'right' });
    await v.settled('moves', (s) => s.camera.target.some((t, i) => !near(t, c2.target[i], 1e-3)) && near(s.camera.yaw, c2.yaw));
    await v.page.click('#fit');
    await v.until('fits', (s) => s.camera.yaw === 0 && s.camera.distance === s.camera.fit);
    assert.equal(await v.eval(() => document.activeElement.id), 'fit');
    // A drag that ends outside the canvas ends.
    await mouse.move(cx, cy);
    await mouse.down();
    await mouse.move(cx, 2, { steps: 3 });
    await mouse.up();
    const c3 = (await v.settled('turns', (s) => s.camera.pitch !== 0)).camera;
    await mouse.move(cx + 40, cy, { steps: 2 });
    assert.ok(near((await v.turns()).camera.yaw, c3.yaw), 'the button is up');
  });

  check('keyboard: every action, and labels', async () => {
    await v.open(`${START}&model=models/${CUBE}`);
    await v.shows('AnimatedMorphCube.glb');
    const { keyboard } = v.page;
    const seen = [];
    for (let i = 0; i < 7; ++i) { // the next one would leave the page
      await keyboard.press('Tab');
      seen.push(await v.eval(() => document.activeElement.id));
    }
    assert.deepEqual(seen, ['open', 'folder', 'fit', 'play', 'panel', 'help', 'canvas']);
    const names = await v.eval(() => [...document.querySelectorAll('button, input, canvas, progress')].filter((e) =>
      !(e.textContent.trim() || e.getAttribute('aria-label') || e.getAttribute('aria-labelledby'))).map((e) => e.id));
    assert.deepEqual(names.filter((id) => id !== 'message-action'), []); // the text of that button comes with its message
    await v.page.focus('#canvas');
    const c0 = await camera();
    await keyboard.press('ArrowRight');
    await keyboard.press('ArrowDown');
    await v.settled('turns', (s) => s.camera.yaw < c0.yaw && s.camera.pitch > c0.pitch);
    await keyboard.press('+');
    await v.settled('zooms', (s) => s.camera.distance < c0.distance);
    await keyboard.down('Shift');
    await keyboard.press('ArrowLeft');
    await keyboard.up('Shift');
    await v.settled('moves', (s) => !near(s.camera.target[0], c0.target[0], 1e-4) || !near(s.camera.target[2], c0.target[2], 1e-4));
    await keyboard.press('f');
    await v.until('fits', (s) => s.camera.yaw === 0 && s.camera.pitch === 0 && s.camera.distance === s.camera.fit);
    await keyboard.press('Space');
    await v.until('pauses', (s) => !s.playing);
    assert.equal(await v.text('play'), 'Play');
    await v.page.focus('#play');
    await keyboard.press('Enter');
    await v.until('plays', (s) => s.playing);
    const open = (await v.status()).panel.open;
    await v.page.focus('#canvas');
    await keyboard.press('p');
    await v.until('panel', (s) => s.panel.open === !open);
    await keyboard.press('p');
    await v.until('panel', (s) => s.panel.open === open);
    await keyboard.press('h');
    assert.ok(await v.eval(() => document.getElementById('controls').open));
    await v.picture('help');
    await keyboard.press('Escape');
    assert.ok(!(await v.eval(() => document.getElementById('controls').open)));
    clean(await v.status());
  });

  check('keyboard: a setting in the panel', async () => {
    const { keyboard } = v.page;
    await v.page.setViewport({ width: 700, height: 800 }); // the docked panel
    await v.until('docks', (s) => s.panel.docked);
    if ((await v.status()).panel.open) {
      await v.page.click('#panel');
      await v.until('closes', (s) => !s.panel.open);
    }
    await v.page.focus('#panel');
    await keyboard.press('Enter');
    await v.until('opens', (s) => s.panel.open);
    assert.equal(await v.eval(() => document.activeElement.id), 'canvas');
    const yaw = (await camera()).yaw;
    const press = async (key) => { // ImGui needs the press and the release in frames of their own
      await keyboard.down(key);
      await v.turns();
      await keyboard.up(key);
      await v.turns();
    };
    for (const key of ['ArrowDown', 'ArrowUp', 'Enter', 'ArrowDown', 'Enter']) await press(key);
    const s = await v.until('chooses the second section', (x) => x.panel.section !== 'Asset');
    assert.equal(s.panel.section, 'Scalability');
    assert.equal(s.camera.yaw, yaw); // the arrows were the panel's
    clean(s);
    await v.picture('docked');
  });

  check('addresses that are refused', async () => {
    const ready = () => v.until('has nothing left to do', (s) => !s.loading && !s.queued && !s.busy); // the next address ends this page
    await v.open(`${START}&model=https://example.org/a.glb`);
    assert.match((await v.until('refuses', (s) => s.running && s.error)).error, /must come from this site/);
    await ready();
    await v.open(`${START}&model=models/none.glb`);
    assert.match((await v.until('refuses', (s) => s.running && s.error)).error, /none\.glb: the server answered 404/);
    assert.match(await v.text('empty'), /No model yet/);
    await ready();
    await v.open('/?backend=opengl');
    assert.match((await v.until('refuses', (s) => s.error)).error, /Unknown backend "opengl"/);
    await ready();
    await v.open(`/?backend=${OTHER}`); // this site has one backend
    await v.until('refuses', (s) => /was built without it/.test(s.error ?? ''));
    assert.equal(await v.text('message-action'), `Use ${TITLE[BACKEND]}`);
    await v.page.click('#message-action');
    await v.until('starts', (s) => s.backend === BACKEND && s.running);
    await ready();
    await v.open('/');
    await v.until('chooses', (s) => s.backend === BACKEND && s.running);
  });

  check('a browser that never answers the request for a WebGPU adapter', async () => {
    const before = () => { GPU.prototype.requestAdapter = () => new Promise(() => {}); };
    await v.open('/', { before });
    if (BACKEND === 'webgl2') { // auto goes on
      assert.equal((await v.until('takes WebGL2', (s) => s.running)).error, null);
      await v.idle();
    } else {
      assert.match((await v.until('refuses', (s) => s.error)).error,
        /^WebGPU is not available: the browser has not answered within \d+ s\. WebGL2 is not available: this site was built without it\.$/);
    }
    await v.open('/?backend=webgpu', { before });
    assert.match((await v.until('refuses', (s) => s.error)).error, /^WebGPU is not available: the browser has not answered within \d+ s\.$/);
    assert.match(await v.text('message-text'), /has not answered/);
    assert.equal(await v.text('message-action'), 'Use WebGL2');
    assert.equal(await v.text('loading'), null);
  });

  if (BACKEND === 'webgl2') {
    check('a page that gets hidden while a program is linked does not wait for a timer', async () => {
      await v.open(START, { before: () => {
        const link = globalThis.link = { open: false, hidden: 0, timers: 0 };
        const hide = (h) => {
          Object.defineProperty(document, 'hidden', { value: h, configurable: true });
          document.dispatchEvent(new Event('visibilitychange'));
        };
        link.hide = hide;
        const gl = WebGL2RenderingContext.prototype, { linkProgram, getProgramParameter } = gl;
        gl.linkProgram = function (...a) { link.open = true; link.hidden += document.hidden; return linkProgram.apply(this, a); };
        gl.getProgramParameter = function (...a) { link.open = false; return getProgramParameter.apply(this, a); };
        const timer = globalThis.setTimeout;
        globalThis.setTimeout = (f, ms, ...a) => {
          if (!link.open || !link.armed || ms > 100) return timer(f, ms, ...a);
          ++link.timers; // the first one: the page is hidden while it waits, and Firefox slows the timers of a hidden page
          timer(() => { if (!document.hidden) hide(true); }, 10);
          return timer(f, 30000, ...a);
        };
      } });
      await v.idle();
      await v.eval(() => { globalThis.link.armed = true; });
      await v.drop([HELMET]);
      const s = await v.until('loads in a hidden page', (x) => x.model === 'DamagedHelmet.glb' && !x.loading, 240);
      assert.equal(s.error, null);
      const link = await v.eval(() => globalThis.link);
      assert.equal(link.timers, 1);
      assert.ok(link.hidden > 0, 'no program was linked in the hidden page');
      await v.eval(() => { globalThis.link.hide(false); });
      clean(await v.until('goes on', (x) => x.frames > s.frames + 5));
    });
  }

  check('a lost device: a message, one new start with the model and the camera, then a button', async () => {
    const lose = () => v.eval(() => globalThis.loseDevice());
    await v.open(`/?backend=${BACKEND}&model=models/${HELMET}`, { before: () => {
      if (globalThis.GPUAdapter) {
        const request = GPUAdapter.prototype.requestDevice;
        GPUAdapter.prototype.requestDevice = async function (...a) {
          const device = await request.apply(this, a);
          globalThis.loseDevice = () => device.destroy();
          return device;
        };
      }
      const get = HTMLCanvasElement.prototype.getContext;
      HTMLCanvasElement.prototype.getContext = function (type, ...a) {
        const context = get.call(this, type, ...a);
        if (type === 'webgl2' && this.id === 'canvas') globalThis.loseDevice = () => context.getExtension('WEBGL_lose_context').loseContext();
        return context;
      };
    } });
    await v.shows('DamagedHelmet.glb');
    await v.page.focus('#canvas');
    await v.page.keyboard.press('ArrowRight');
    const { camera: turned } = await v.settled('turns', (s) => s.camera.yaw !== 0);
    await lose();
    await v.page.keyboard.press('ArrowRight'); // a still picture notices nothing; the next frame does
    await v.until('starts again', (s) => s.restarts === 1, 120);
    assert.match(await v.text('message-text'), /graphics device was lost \(.+\)\. The viewer starts again\./);
    const s = await v.shows('DamagedHelmet.glb');
    assert.equal(s.error, null);
    assert.ok(s.camera.yaw <= turned.yaw && s.camera.yaw > turned.yaw - 0.2, `${s.camera.yaw}, before ${turned.yaw}`);
    await v.until('draws', (x) => x.frames > s.frames + 5);
    assert.ok((await v.picture('restarted')).spread > 20);
    assert.match(await v.text('message-text'), /starts again/); // the user can read it

    await lose();
    await v.page.focus('#canvas');
    await v.page.keyboard.press('ArrowRight');
    await v.until('stops', (x) => !x.running && /lost again/.test(x.error ?? ''), 120);
    assert.equal(await v.text('message-action'), 'Restart');
    await v.page.click('#message-action');
    await v.until('starts', (x) => x.restarts === 2 && x.running, 120);
    assert.equal((await v.shows('DamagedHelmet.glb')).error, null);
  });
});

describe(`touch, ${BACKEND}`, () => {
  let v;
  const check = suite({ prefs: TOUCH }, () => v, (next) => { v = next; }, async () => {
    await v.open(`${START}&model=models/${CUBE}`, { width: 360, height: 740 });
    await v.shows('AnimatedMorphCube.glb');
  });

  // Taps go to every size of the page: nothing is cut off, and a finger hits each button.
  const fits = async (name) => {
    const r = await v.eval(() => ({
      coarse: matchMedia('(pointer: coarse)').matches, overflow: document.documentElement.scrollWidth - innerWidth,
      buttons: [...document.querySelectorAll('#toolbar button')].filter((b) => !b.hidden).map((b) => {
        const { x, y, right, bottom, width, height } = b.getBoundingClientRect();
        return { id: b.id, inside: x >= 0 && y >= 0 && right <= innerWidth && bottom <= innerHeight, width, height, cut: b.scrollWidth > b.clientWidth };
      }) }));
    assert.ok(r.coarse, 'Firefox does not emulate a touch screen');
    assert.ok(r.overflow <= 0, `${name}: ${r.overflow} pixels too wide`);
    for (const b of r.buttons) assert.ok(b.inside && b.width >= 44 && b.height >= 44 && !b.cut, `${name}: ${JSON.stringify(b)}`);
    return r.buttons.map((b) => b.id);
  };

  check('a phone: buttons, one finger, two fingers, a double tap', async () => {
    await v.open(`${START}&model=models/${CUBE}`, { width: 360, height: 740 });
    await v.shows('AnimatedMorphCube.glb');
    assert.deepEqual(await fits('phone'), ['open', 'fit', 'play', 'panel', 'help']);
    const s0 = await v.status();
    assert.ok(!s0.panel.open && s0.panel.docked);
    await v.picture('phone');
    const b = await v.box('canvas');
    const x = b.x + b.width / 2, y = b.y + b.height / 2;
    const screen = v.page.touchscreen;
    const one = await screen.touchStart(x, y);
    for (let i = 1; i <= 4; ++i) await one.move(x + 15 * i, y);
    await one.end();
    const turned = await v.settled('turns', (s) => s.camera.yaw < -0.2);
    assert.equal(turned.camera.distance, s0.camera.distance);

    const [a, c] = [await screen.touchStart(x - 30, y), await screen.touchStart(x + 30, y)];
    for (let i = 1; i <= 4; ++i) {
      await a.move(x - 30 - 10 * i, y);
      await c.move(x + 30 + 10 * i, y);
    }
    const pinched = await v.settled('zooms', (s) => s.camera.distance < s0.camera.distance * 0.7);
    for (let i = 1; i <= 4; ++i) {
      await a.move(x - 70, y + 10 * i);
      await c.move(x + 70, y + 10 * i);
    }
    await a.end();
    await c.end();
    const moved = await v.settled('moves', (s) => !near(s.camera.target[1], s0.camera.target[1], 1e-3));
    assert.ok(near(moved.camera.yaw, turned.camera.yaw));
    assert.ok(moved.camera.distance <= pinched.camera.distance * 1.05);

    await screen.tap(x, y);
    await screen.tap(x, y);
    await v.until('fits', (s) => s.camera.yaw === 0 && s.camera.distance === s.camera.fit);
    assert.equal(await v.eval(() => scrollY + (visualViewport?.scale ?? 1)), 1); // the page itself did not move
    clean(await v.status());
  });

  check('a phone: the panel under the image, scrolled and tapped', async () => {
    const before = await v.picture();
    await v.page.touchscreen.tap(...Object.values(await v.eval(() => {
      const { x, y, width, height } = document.getElementById('panel').getBoundingClientRect();
      return { x: x + width / 2, y: y + height / 2 };
    })));
    const s = await v.until('opens', (x) => x.panel.open);
    assert.ok(!s.panel.beside);
    assert.equal(s.panel.image[0], s.size[0]);
    assert.ok(s.panel.image[1] < s.size[1] / 2);
    await v.until('draws', (x) => x.frames > s.frames + 5);
    assert.ok(difference(before, await v.picture('phone-panel')) > 5);
    const b = await v.box('canvas');
    const scale = s.size[1] / b.height;
    const top = b.y + s.panel.image[1] / scale;
    const tap = async (y) => { await v.page.touchscreen.tap(b.x + b.width / 2, y); await v.turns(20); };
    await tap(top + 32); // the list of sections
    await v.picture('phone-list');
    await tap(b.y + b.height - 32); // its last entry
    assert.equal((await v.until('chooses', (x) => x.panel.section !== 'Asset')).panel.section, 'Device');
    const { camera } = await v.status();
    const finger = await v.page.touchscreen.touchStart(b.x + 100, b.y + b.height - 60);
    for (let i = 1; i <= 4; ++i) await finger.move(b.x + 100, b.y + b.height - 60 - 30 * i);
    await finger.end();
    assert.deepEqual((await v.turns(20)).camera, camera); // a finger on the panel does not turn the model
    await v.picture('phone-scrolled');
    // The free part still turns it.
    const image = await v.page.touchscreen.touchStart(b.x + 100, b.y + 100);
    for (let i = 1; i <= 4; ++i) await image.move(b.x + 100 + 15 * i, b.y + 100);
    await image.end();
    clean(await v.settled('turns', (x) => x.camera.yaw < camera.yaw - 0.2));
  });

  check('a phone on its side, a tablet', async () => {
    await v.page.setViewport({ width: 740, height: 360 });
    const side = await v.until('turns the page', (s) => s.panel.beside);
    await fits('phone on its side');
    assert.ok(side.size[1] >= 350, 'the tool bar takes no height'); // it is at the left
    await v.until('draws', (s) => s.frames > side.frames + 5);
    await v.picture('phone-side');
    await v.page.setViewport({ width: 820, height: 1180 });
    const tablet = await v.until('resizes', (s) => s.size[0] >= 820);
    await fits('tablet');
    assert.ok(tablet.panel.beside && tablet.panel.docked);
    await v.until('draws', (s) => s.frames > tablet.frames + 5);
    clean(await v.status());
    await v.picture('tablet');
  });
});

describe(`without ${TITLE[BACKEND]}`, () => {
  let v;
  before(async () => { v = await Viewer.start({ prefs: BACKEND === 'webgpu' ? { 'dom.webgpu.enabled': false } : { 'webgl.disabled': true }, without: true }); });
  after(() => v?.close());

  test('the page says so and offers the other one', async () => {
    await v.open(`/?backend=${BACKEND}`);
    const s = await v.until('refuses', (x) => x.error);
    assert.match(s.error, new RegExp(`${TITLE[BACKEND]} is not available: .*${TITLE[BACKEND]}.*switched off`));
    assert.match(await v.text('message-text'), /not available/);
    assert.equal(await v.text('message-action'), `Use ${TITLE[OTHER]}`);
    await v.picture('without');
    await v.page.click('#message-action');
    await v.until('asks for the other one', (x) => new RegExp(TITLE[OTHER]).test(x.error ?? ''));
    assert.equal(await v.eval(() => new URLSearchParams(location.search).get('backend')), OTHER);
  });
});
