// What the installed Firefox offers (plan F10 Task 1): WebGPU and WebGL2 in each launch mode of launch.mjs.
//
//   python scripts/run_medium.py --timeout 600 --temp build/f10/tmp -- node tools/webtest/probe.mjs --all --out docs/caps
//
// --all | --mode <mode>   --api webgpu|webgl2 (default: both)   --out <dir>: firefox-webgpu.json, firefox-webgl2.json
// --firefox <exe>
// Each probe has its own browser, because a refused software adapter crashes Firefox. Exit 0 = every API passed in at
// least one of the modes, 1 = not.
import fs from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { parseArgs as parse } from 'node:util';
import { launchFirefox, MODES, prefsOf, serve } from './launch.mjs';

const HERE = path.dirname(fileURLToPath(import.meta.url));
const APIS = ['webgpu', 'webgl2'];
const PROBE_TIMEOUT_MS = 90000;
const CLEAR = [255, 128, 64, 255];
const TRIANGLE = [0, 255, 0, 255];
const SOFTWARE = /Basic Render|WARP|SwiftShader|llvmpipe|softpipe|software/i;

function judgePixels(pixels) {
  const near = (a, b) => a?.length === 4 && a.every((v, i) => Math.abs(v - b[i]) <= 1);
  if (!near(pixels?.corner, CLEAR)) return `pixel (0,0) is ${pixels?.corner}, expected ${CLEAR}`;
  if (!near(pixels.triangle, TRIANGLE)) return `the triangle pixel is ${pixels.triangle}, expected ${TRIANGLE}`;
  return null;
}

// null = PASS, else the exact reason.
export function judgeWebgpu(r) {
  if (r.error || r.stage !== 'done') return `${r.stage}: ${r.error}`;
  if (r.uncapturedErrors.length) return `uncaptured errors: ${r.uncapturedErrors.join(' | ')}`;
  const fallback = r.adapter.info.isFallbackAdapter;
  if (fallback === undefined) return 'the adapter does not report isFallbackAdapter';
  if (fallback) return 'software adapter (isFallbackAdapter)';
  return judgePixels(r.pixels);
}

export function judgeWebgl2(r) {
  if (r.error || r.stage !== 'done') return `${r.stage}: ${r.error}`;
  if (!r.unmaskedRenderer) return 'the context does not report its renderer';
  if (SOFTWARE.test(r.unmaskedRenderer)) return `software renderer: ${r.unmaskedRenderer}`;
  return judgePixels(r.pixels);
}

// runs: [{ mode, error, report, ... }] in the order of MODES. The full report is kept once, for the gate mode.
export function capsFile(api, header, runs) {
  const gate = runs.find((r) => r.error === null) ?? null;
  return {
    api, ...header, gateMode: gate?.mode ?? null,
    modes: runs.map(({ report, error, ...run }) => ({
      ...run, result: error === null ? 'PASS' : 'FAIL', error, pixels: report?.pixels ?? null,
      ...(api === 'webgpu' ? { submitAndMap100Ms: report?.submitAndMap100Ms ?? null, submitAndMapNudged100Ms: report?.submitAndMapNudged100Ms ?? null } : {}),
    })),
    report: gate?.report ?? null,
  };
}

export function parseArgs(argv) {
  const { values } = parse({ args: argv, options: {
    all: { type: 'boolean' }, mode: { type: 'string' }, api: { type: 'string' }, out: { type: 'string' }, firefox: { type: 'string' } } });
  if (!values.all === !values.mode) throw new Error('give --all or --mode <mode>');
  if (values.mode) prefsOf(values.mode); // throws for an unknown mode
  if (values.api && !APIS.includes(values.api)) throw new Error(`unknown api '${values.api}' (${APIS.join(' | ')})`);
  return { modes: values.all ? MODES : [values.mode], apis: values.api ? [values.api] : APIS, out: values.out, exe: values.firefox };
}

function deadline(ms) {
  let timer;
  const promise = new Promise((_, reject) => { timer = setTimeout(() => reject(new Error(`no answer after ${ms / 1000} s`)), ms); });
  return { promise, clear: () => clearTimeout(timer) };
}

/** One mode of one API. Never throws: a failure is the `error` of the result. `launch` is replaced in the tests. */
export async function probe(api, mode, exe, url, launch = launchFirefox) {
  const run = { mode, prefs: prefsOf(mode), firefox: null, window: null };
  let browser;
  const limit = deadline(PROBE_TIMEOUT_MS);
  try {
    let version;
    ({ browser, version, window: run.window } = await launch({ mode, exe }));
    run.firefox = version;
    const gone = new Promise((_, reject) => { browser.once('disconnected', () => reject(new Error('Firefox ended during the probe (crash)'))); });
    gone.catch(() => {}); // our own close() also disconnects, and nothing may wait for `gone` then
    const page = await browser.newPage();
    const errors = [];
    page.on('pageerror', (e) => errors.push(e.message));
    await page.goto(`${url}/probe.html`, { waitUntil: 'load' });
    const report = await Promise.race([gone, limit.promise,
      page.evaluate((name) => window[name](), api === 'webgpu' ? 'probeWebgpu' : 'probeWebgl2')]);
    if (run.window) run.window.page = await page.evaluate(() => ({ screenX, screenY, visibility: document.visibilityState }));
    const error = errors.length ? `page error: ${errors.join(' | ')}` : (api === 'webgpu' ? judgeWebgpu : judgeWebgl2)(report);
    return { ...run, error, report };
  } catch (e) {
    return { ...run, error: `browser: ${e.message}`, report: null };
  } finally {
    limit.clear();
    await browser?.close().catch(() => {}); // already gone after a crash
  }
}

async function main() {
  const args = parseArgs(process.argv.slice(2));
  const server = await serve(HERE);
  let ok = true;
  try {
    for (const api of args.apis) {
      const runs = [];
      for (const mode of args.modes) {
        const run = await probe(api, mode, args.exe, server.url);
        console.log(`${api} ${mode}: ${run.error === null ? 'PASS' : `FAIL ${run.error}`}`);
        if (run.report) console.log(JSON.stringify(run.report));
        runs.push(run);
      }
      const file = capsFile(api, { date: new Date().toISOString().slice(0, 10), os: process.platform }, runs);
      console.log(`${api}: gate mode ${file.gateMode ?? 'none'}`);
      ok &&= file.gateMode !== null;
      if (args.out) {
        await fs.mkdir(args.out, { recursive: true });
        await fs.writeFile(path.join(args.out, `firefox-${api}.json`), `${JSON.stringify(file, null, 2)}\n`);
      }
    }
  } finally {
    await server.close();
  }
  process.exitCode = ok ? 0 : 1;
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  main().catch((e) => { console.error(`probe.mjs: ${e.message}`); process.exitCode = 2; });
}
