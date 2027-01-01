// Starts the installed Firefox for the web tests (plan F10 Task 1): Puppeteer over WebDriver BiDi, a throw-away profile,
// no browser download. Start every script that uses it through scripts/run_medium.py: its job ends the whole process tree in
// every case, and Firefox gets medium integrity (assumed, not tested: an elevated Firefox starts itself again outside the
// tree).
//
// Puppeteer is the pinned one of tools/refgen (no second install). ENG_REFGEN_DIR names another directory that has the
// installed node_modules, for a tree without its own.
import childProcess from 'node:child_process';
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

// Puppeteer ends a Firefox that needs more than 5 s to exit with taskkill. Its lines about child processes that ended by
// themselves would stand in the log of a passing run ("could not be terminated"). Its exit code still counts.
const execSync = childProcess.execSync;
childProcess.execSync = (command, options) =>
  execSync(command, command.startsWith('taskkill ') ? { ...options, stdio: 'ignore' } : options);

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

// prefs, env: added to those of the mode (plan F17 Task 13: the fake microphone of the audio tests;
// tests/web/viewer_page.mjs: a touch screen).
// { browser, mode, version, pid, window }. pid: the process that was started (the Firefox launcher; its child is the
// browser). window: null when headless, else the bounds that Firefox reports after the move.
export async function launchFirefox({ mode, exe, prefs = {}, env = {} }) {
  checkMode(mode);
  const puppeteer = await loadPuppeteer();
  const headless = mode !== 'headed-offscreen';
  const browser = await puppeteer.launch({
    browser: 'firefox', executablePath: firefoxPath(exe), headless,
    args: headless ? [] : ['-width', String(OFFSCREEN.width), '-height', String(OFFSCREEN.height)],
    extraPrefsFirefox: { ...prefsOf(mode), ...prefs },
    timeout: 90000, // a start on a busy machine needs more than the default of 30 s
    env: { ...process.env, MOZ_CRASHREPORTER_DISABLE: '1', ...env }, // a crash is a test result, not a report of the user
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

// Ends this Firefox and only this one, also when it does not answer. It resolves after the process ended.
export async function closeFirefox(browser) {
  const child = browser.process();
  const ended = child.exitCode !== null || child.signalCode !== null ? Promise.resolve()
    : new Promise((resolve) => { child.once('exit', resolve); });
  let timer;
  const late = new Promise((resolve) => { timer = setTimeout(resolve, 20000, 'late'); });
  const closed = Promise.all([browser.close().catch(() => {}), ended]); // close() fails when Firefox is already gone
  if (await Promise.race([closed, late]) === 'late') {
    try { if (process.platform === 'win32') childProcess.execSync(`taskkill /pid ${child.pid} /T /F`); } catch { /* kill() is next */ }
    child.kill('SIGKILL');
    await ended;
  }
  clearTimeout(timer);
}

export class CrashError extends Error {}

// (promise, limit) => the first of: the promise, the rejection of `limit`, a CrashError when Firefox ends ("Firefox ended during
// <what> (crash)"). The end also rejects the open call ("Target closed"), and sometimes before 'disconnected': the call then waits
// up to `graceMs` for that event, so that the reason is the end of Firefox.
export function guard(browser, what, graceMs = 2000) {
  const gone = new Promise((_, reject) => { browser.once('disconnected', () => reject(new CrashError(`Firefox ended during ${what} (crash)`))); });
  gone.catch(() => {});
  const settle = async (e) => {
    if (/closed/i.test(e.message)) {
      let timer;
      const grace = new Promise((resolve) => { timer = setTimeout(resolve, graceMs); });
      try { await Promise.race([gone, grace]); } finally { clearTimeout(timer); }
    }
    throw e;
  };
  return (promise, limit) => Promise.race([promise.catch(settle), gone, limit]);
}

const MIME = {
  '.html': 'text/html; charset=utf-8', '.js': 'text/javascript; charset=utf-8', '.mjs': 'text/javascript; charset=utf-8',
  '.json': 'application/json', '.wasm': 'application/wasm', '.css': 'text/css; charset=utf-8', '.png': 'image/png',
};

// The absolute path of `name` below `root`, or null when it leads out of it.
export function below(root, name) {
  const base = path.resolve(root) + path.sep;
  const file = path.resolve(base, `.${path.sep}${name}`);
  return file.startsWith(base) ? file : null;
}

// The answer of a route with the content of a file below `root`.
export async function answerFile(root, name) {
  const file = below(root, name);
  if (!file) return { status: 403, type: 'text/plain', body: 'forbidden' };
  try {
    return { type: MIME[path.extname(file).toLowerCase()] ?? 'application/octet-stream', body: await fsp.readFile(file) };
  } catch {
    return { status: 404, type: 'text/plain', body: 'not found' };
  }
}

// Ports from 1024 on that a browser does not open (https://fetch.spec.whatwg.org/#port-blocking; Firefox: "deniedPortAccess").
// The system can give one of them to listen(0): the dynamic ports of Windows may start at 1024.
const BLOCKED_PORTS = new Set([1719, 1720, 1723, 2049, 3659, 4045, 4190, 5060, 5061, 6000, 6566, 6665, 6666, 6667, 6668, 6669, 6679,
  6697, 10080]);

// Serves the files below `root` on 127.0.0.1 (a secure context) with a random port. routes: { '/path': async (req) =>
// ({ status = 200, type, body }) }, they win over files. A route that ends with '/' takes every path below it:
// async (req, rest) => ...
export async function serve(root, routes = {}) {
  const answer = async (req) => {
    const name = decodeURIComponent(new URL(req.url, 'http://127.0.0.1').pathname);
    if (Object.hasOwn(routes, name)) return routes[name](req);
    const prefix = Object.keys(routes).find((r) => r.length > 1 && r.endsWith('/') && name.startsWith(r));
    if (prefix) return routes[prefix](req, name.slice(prefix.length));
    return answerFile(root, name);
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
  let port;
  for (;;) {
    await new Promise((resolve, reject) => server.once('error', reject).listen(0, '127.0.0.1', resolve));
    port = server.address().port;
    if (!BLOCKED_PORTS.has(port)) break;
    await new Promise((resolve) => { server.close(resolve); });
  }
  return {
    url: `http://127.0.0.1:${port}`,
    close: () => new Promise((resolve) => { server.close(resolve); server.closeAllConnections(); }),
  };
}
