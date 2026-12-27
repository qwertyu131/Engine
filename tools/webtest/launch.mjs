// Starts the installed Firefox for the web tests (plan F10 Task 1): Puppeteer over WebDriver BiDi, a throw-away profile,
// no browser download. Start every script that uses it through scripts/run_medium.py: its job ends the whole process tree in
// every case, and Firefox gets medium integrity (assumed, not tested: an elevated Firefox starts itself again outside the
// tree).
//
// Puppeteer is the pinned one of tools/refgen (no second install). ENG_REFGEN_DIR names another directory that has the
// installed node_modules, for a tree without its own.
import fs from 'node:fs';
import fsp from 'node:fs/promises';
import http from 'node:http';
import { createRequire } from 'node:module';
import path from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';

const HERE = path.dirname(fileURLToPath(import.meta.url));

// In the order of preference. Headless Firefox on Windows has WebGPU off without one of the two prefs (plan F10 1.1).
export const MODES = ['headless-gpu-process', 'headless-in-parent', 'headed-offscreen'];

const MODE_PREFS = {
  'headless-gpu-process': { 'layers.gpu-process.allow-headless': true },
  'headless-in-parent': { 'dom.webgpu.allow-in-parent': true },
  'headed-offscreen': { 'widget.windows.window_occlusion_tracking.enabled': false }, // assumed: else the page can count as hidden
};

function checkMode(mode) {
  if (!Object.hasOwn(MODE_PREFS, mode)) throw new Error(`unknown mode '${mode}' (${MODES.join(' | ')})`);
}

// The exact extraPrefsFirefox of a mode.
export function prefsOf(mode) {
  checkMode(mode);
  return {
    ...MODE_PREFS[mode],
    'dom.webgpu.testing.assert-hardware-adapter': true, // Firefox crashes instead of using a software adapter
    'webgl.sanitize-unmasked-renderer': false, // the real GPU name instead of a class of similar GPUs
  };
}

export function firefoxPath(exe) {
  const candidates = exe ? [exe] : [process.env.REFGEN_FIREFOX, 'C:\\Program Files\\Mozilla Firefox\\firefox.exe',
    '/usr/bin/firefox', '/Applications/Firefox.app/Contents/MacOS/firefox'].filter(Boolean);
  const found = candidates.find((p) => fs.existsSync(p));
  if (!found) throw new Error(`Firefox not found (tried: ${candidates.join(', ')})`);
  return found;
}

async function loadPuppeteer() {
  const dirs = [path.join(HERE, '..', 'refgen'), process.env.ENG_REFGEN_DIR].filter(Boolean);
  for (const dir of dirs) {
    let file;
    try {
      file = createRequire(path.join(path.resolve(dir), 'package.json')).resolve('puppeteer');
    } catch {
      continue;
    }
    return (await import(pathToFileURL(file))).default;
  }
  throw new Error(`puppeteer is not installed in ${dirs.join(' or ')}: run "npm ci" in tools/refgen or set ENG_REFGEN_DIR`);
}

// Left of and above every real monitor.
const OFFSCREEN = { left: -20000, top: -20000, width: 800, height: 800 };

// { browser, mode, version, pid, window }. pid: the process that was started (the Firefox launcher; its child is the
// browser). window: null when headless, else the bounds that Firefox reports after the move.
export async function launchFirefox({ mode, exe }) {
  checkMode(mode);
  const puppeteer = await loadPuppeteer();
  const headless = mode !== 'headed-offscreen';
  const browser = await puppeteer.launch({
    browser: 'firefox', executablePath: firefoxPath(exe), headless,
    args: headless ? [] : ['-width', String(OFFSCREEN.width), '-height', String(OFFSCREEN.height)],
    extraPrefsFirefox: prefsOf(mode),
    env: { ...process.env, MOZ_CRASHREPORTER_DISABLE: '1' }, // a crash is a test result, not a report of the user
  });
  try {
    let window = null;
    if (!headless) {
      const id = await (await browser.pages())[0].windowId();
      await browser.setWindowBounds(id, OFFSCREEN);
      window = await browser.getWindowBounds(id);
    }
    return { browser, mode, version: await browser.version(), pid: browser.process().pid, window };
  } catch (e) {
    await browser.close();
    throw e;
  }
}

const MIME = {
  '.html': 'text/html; charset=utf-8', '.js': 'text/javascript; charset=utf-8', '.mjs': 'text/javascript; charset=utf-8',
  '.json': 'application/json', '.wasm': 'application/wasm', '.css': 'text/css; charset=utf-8', '.png': 'image/png',
};

// Serves the files below `root` on 127.0.0.1 (a secure context) with a random port. routes: { '/path': async (req) =>
// ({ status = 200, type, body }) }, they win over files.
export async function serve(root, routes = {}) {
  const base = path.resolve(root) + path.sep;
  const answer = async (req) => {
    const name = decodeURIComponent(new URL(req.url, 'http://127.0.0.1').pathname);
    if (Object.hasOwn(routes, name)) return routes[name](req);
    const file = path.resolve(base, `.${path.sep}${name}`);
    if (!file.startsWith(base)) return { status: 403, type: 'text/plain', body: 'forbidden' };
    try {
      return { type: MIME[path.extname(file).toLowerCase()] ?? 'application/octet-stream', body: await fsp.readFile(file) };
    } catch {
      return { status: 404, type: 'text/plain', body: 'not found' };
    }
  };
  const server = http.createServer(async (req, res) => {
    let r;
    try {
      r = await answer(req);
    } catch (e) {
      r = { status: 500, type: 'text/plain', body: String(e) };
    }
    res.writeHead(r.status ?? 200, { 'Content-Type': r.type, 'Cache-Control': 'no-store' });
    res.end(r.body);
  });
  await new Promise((resolve, reject) => server.once('error', reject).listen(0, '127.0.0.1', resolve));
  return {
    url: `http://127.0.0.1:${server.address().port}`,
    close: () => new Promise((resolve) => { server.close(resolve); server.closeAllConnections(); }),
  };
}
