// apps/headless of a web build in the installed Firefox (plan F10 Task 15): the command line, the files and the exit codes of
// the native program. Start it through scripts/run_medium.py, as run.mjs.
//
//   node tools/webtest/webheadless.mjs --module build/web-webgpu/apps/headless/headless.js [--mode auto|<MODES>]
//     [--timeout <s per case>] [--report-timeout <s>] [--firefox <exe>] -- <headless arguments>
//   node tools/webtest/webheadless.mjs --module ... --serve --backend webgpu|webgl2        (scripts/run_golden.py)
//
// headless --backend: webgpu, webgl2 (= gles) or cpu. Before a case its files are copied into the memory file system: the
// directory of the scene and the files outside of it that a .gltf names, --ini, --interact, --config-dir, --user-dir, the
// shader pack of the backend in --shader-dir, and environments/ and f02/cube_faces.png of --asset-dir (default tests/assets).
// --out, --dump-caps and --dump-cvars are copied back.
//
// --serve: one Firefox for all cases, a new page and so a new program for each. The first line on stdout is {"report": {...}}
// or {"skipped": reason}. Then each line {"args": [...]} on stdin has one answer {"code", "stdout", "stderr", "ended"}. The
// end of stdin ends it. "ended" is null, or why Firefox is gone (it ended, or the case was over its time limit): then this
// program exits too, and the caller starts another one.
//
// --report-timeout: seconds from the start of a Firefox to its report (default 120, times ENG_TEST_TIMEOUT_SCALE). Not in it:
// the start itself, which launch.mjs gives up after 90 s. Over it the exit code is 124, without a line on stdout.
//
// Exit codes: those of run.mjs. With --serve: 0 after the end of stdin, 1 / 124 after "ended", 77 after "skipped".
import crypto from 'node:crypto';
import fs from 'node:fs';
import path from 'node:path';
import readline from 'node:readline';
import { setTimeout as delay } from 'node:timers/promises';
import { fileURLToPath } from 'node:url';
import { parseArgs as parse } from 'node:util';
import { closeFirefox, firefoxPath, launchFirefox, MODES, prefsOf, serve } from './launch.mjs';
import { CrashError, exitCode, filesBelow, identify, judge, programRoutes, saveFile, startProgram, TextOrder, TimeoutError, warnStaleShaders } from './run.mjs';

const HERE = path.dirname(fileURLToPath(import.meta.url));
const ASSETS = path.join(HERE, '..', '..', 'tests', 'assets');
const SKIP = 77, TIMEOUT = 124;
const FLAGS = ['--warp', '--no-validation', '--autodetect', '--help', '-h']; // the options of headless without a value
const PACKS = { webgpu: 'wgsl.shaderpack', webgl2: 'glsl-es300.shaderpack' };
const log = (text) => process.stderr.write(`web: ${text}\n`);

export function parseArgs(argv) {
  const split = argv.includes('--') ? argv.indexOf('--') : argv.length;
  const args = argv.slice(split + 1);
  const { values } = parse({ args: argv.slice(0, split), options: {
    module: { type: 'string' }, serve: { type: 'boolean', default: false }, backend: { type: 'string' },
    mode: { type: 'string', default: 'auto' }, timeout: { type: 'string', default: '600' }, firefox: { type: 'string' },
    'report-timeout': { type: 'string', default: String(120 * Number(process.env.ENG_TEST_TIMEOUT_SCALE || 1)) } } });
  if (!values.module) throw new Error('--module <headless.js> is missing');
  if (values.serve && split !== argv.length) throw new Error('--serve takes the arguments of headless on stdin');
  // The backend of the browser. A case on the CPU needs none, so it takes WebGL2, which every Firefox has.
  const backend = values.serve ? values.backend : args[args.indexOf('--backend') + 1] === 'webgpu' ? 'webgpu' : 'webgl2';
  if (!Object.hasOwn(PACKS, backend ?? '')) throw new Error(`--backend ${Object.keys(PACKS).join('|')} is missing or wrong`);
  if (values.mode !== 'auto') prefsOf(values.mode); // throws for an unknown mode
  const [timeout, reportTimeout] = ['timeout', 'report-timeout'].map((name) => {
    const seconds = Number(values[name]);
    if (!(seconds > 0 && seconds < 2 ** 31 / 1000)) throw new Error(`--${name} must be a number of seconds > 0`);
    return seconds;
  });
  return { ...values, backend, timeout, reportTimeout, modes: values.mode === 'auto' ? MODES : [values.mode], args };
}

// "../x/a%20b.png" of a .gltf -> its file. Only what lies outside the directory of the scene matters here.
function namedFiles(scene) {
  if (path.extname(scene).toLowerCase() !== '.gltf') return [];
  let gltf;
  try {
    gltf = JSON.parse(fs.readFileSync(scene, 'utf8'));
  } catch {
    return []; // headless reports it
  }
  return [...(gltf.buffers ?? []), ...(gltf.images ?? [])].map((o) => o?.uri).filter((u) => typeof u === 'string' && !u.startsWith('data:'))
    .map((u) => { try { return path.resolve(path.dirname(scene), decodeURIComponent(u)); } catch { return scene; } });
}

// The arguments for the web program, and the files that go in and come out (absolute paths of the host). A file that is not
// there is left out: headless reports it with its own text and exit code.
export function filesOf(argv, backend) {
  const args = [], inputs = [], outputs = [];
  const absolute = (p) => { const file = path.resolve(p); args.push(file.replaceAll('\\', '/')); return file; };
  let assets = null;
  for (let i = 0; i < argv.length; ++i) {
    const key = argv[i], value = argv[i + 1];
    args.push(key);
    if (FLAGS.includes(key) || value === undefined) continue;
    ++i;
    if (key === '--backend') {
      args.push(value === 'webgl2' ? 'gles' : value);
    } else if (key === '--scene' && !value.startsWith('builtin:')) {
      const scene = absolute(value);
      if (fs.existsSync(scene)) inputs.push(path.dirname(scene), ...namedFiles(scene));
    } else if (['--ini', '--interact', '--config-dir', '--user-dir'].includes(key)) {
      inputs.push(absolute(value));
    } else if (key === '--shader-dir') {
      inputs.push(path.join(absolute(value), PACKS[backend]));
    } else if (key === '--asset-dir') {
      assets = absolute(value);
    } else if (['--out', '--dump-caps', '--dump-cvars'].includes(key)) {
      outputs.push(absolute(value));
    } else if (key === '--cvar' && /^r\.IBL\.Environment=.*\.hdr$/i.test(value)) {
      const [name, file] = [value.slice(0, value.indexOf('=')), value.slice(value.indexOf('=') + 1)];
      inputs.push(path.resolve(file));
      args.push(`${name}=${path.resolve(file).replaceAll('\\', '/')}`);
    } else {
      args.push(value);
    }
  }
  if (!assets && argv.includes('--scene')) {
    args.push('--asset-dir');
    assets = absolute(ASSETS);
  }
  if (assets) inputs.push(path.join(assets, 'environments'), path.join(assets, 'f02', 'cube_faces.png'));
  return { args, outputs, inputs: [...new Set(filesBelow(inputs.filter((p) => fs.existsSync(p))))] };
}

// A promise that is rejected after `seconds`, for Promise.race. clear() when it is not needed any more.
function timeLimit(seconds, text) {
  let timer;
  const over = new Promise((_, reject) => { timer = setTimeout(() => reject(new TimeoutError(text)), seconds * 1000); });
  over.catch(() => {});
  return { over, clear: () => clearTimeout(timer) };
}

// One Firefox and the server of its pages. open() before run(), close() at the end.
class Browser {
  constructor(o) { this.o = o; this.routes = {}; }

  // The report, or { skipped: reason }.
  async open() {
    this.server = await serve(HERE, this.routes);
    try {
      firefoxPath(this.o.firefox);
    } catch (e) {
      return { skipped: e.message };
    }
    const reasons = [];
    for (const mode of this.o.modes) {
      this.firefox = await launchFirefox({ mode, exe: this.o.firefox });
      const { browser } = this.firefox;
      this.gone = new Promise((_, reject) => { browser.once('disconnected', () => reject(new CrashError('Firefox ended during the run (crash)'))); });
      this.gone.catch(() => {});
      let reason;
      const limit = timeLimit(this.o.reportTimeout, `no report of the browser within ${this.o.reportTimeout} s (${mode})`);
      try {
        const page = await this.#page(limit.over);
        const report = await this.#guarded(identify(page, this.firefox, mode, this.o.backend), limit.over);
        reason = judge(this.o.backend, report);
        await page.close();
        if (!reason) return { report };
      } catch (e) {
        if (this.o.backend !== 'webgpu' || !(e instanceof CrashError)) throw e;
        reason = 'Firefox ended at the request for an adapter'; // that is how it refuses a software adapter
      } finally {
        limit.clear();
      }
      reasons.push(`${mode}: ${reason}`);
      await closeFirefox(browser);
      this.firefox = null;
    }
    return { skipped: `no hardware adapter for ${this.o.backend} (${reasons.join('; ')})` };
  }

  // The end of Firefox also rejects the open call ("Target closed"), and sometimes before 'disconnected': then the reason is
  // the end of Firefox, if that event comes within 2 s.
  #guarded(promise, limit) {
    const call = promise.catch(async (e) => {
      if (/closed/i.test(e.message)) await Promise.race([this.gone, delay(2000, null, { ref: false })]);
      throw e;
    });
    return Promise.race([call, this.gone, limit]);
  }

  async #page(limit) {
    const page = await this.#guarded(this.firefox.browser.newPage(), limit);
    await this.#guarded(page.goto(`${this.server.url}/harness.html`, { waitUntil: 'load' }), limit);
    return page;
  }

  // { code, stdout, stderr, ended } of one case; write({ err, text }) gets each line at once.
  async run(argv, write = () => {}) {
    const streams = { stdout: '', stderr: '' };
    const say = (line) => { streams[line.err ? 'stderr' : 'stdout'] += `${line.text}\n`; write(line); };
    const text = new TextOrder(say);
    const base = `/${crypto.randomUUID()}`; // other pages of this machine cannot guess it
    const time = timeLimit(this.o.timeout, `timeout: ${this.o.timeout} s`), limit = time.over;
    let routes = {}, code, ended = null;
    try {
      const { args, inputs, outputs } = filesOf(argv, this.o.backend);
      let finished;
      const result = new Promise((resolve) => { finished = resolve; });
      const save = (i, data) => Object.hasOwn(outputs, i) && saveFile(outputs[i], data);
      const program = { module: this.o.module, files: inputs, args, text, save, finished };
      routes = programRoutes(base, program);
      Object.assign(this.routes, routes);
      const page = await this.#page(limit);
      await this.#guarded(startProgram(page, base, program, { files: outputs }), limit);
      const r = await this.#guarded(result, limit);
      text.flush();
      for (const e of r.errors) say({ err: true, text: `web: ${e}` });
      if (r.code === null && !r.errors.length) say({ err: true, text: 'web: the program gave no exit code' });
      code = exitCode(r);
      await this.#guarded(page.close(), limit); // its device and its memory
    } catch (e) {
      // The state of the page is not known after any of these, so no further case runs in this Firefox.
      text.flush();
      ended = e.message;
      say({ err: true, text: `web: ${ended}` });
      code = e instanceof TimeoutError ? TIMEOUT : 1;
    }
    time.clear();
    for (const r of Object.keys(routes)) delete this.routes[r];
    return { code, ...streams, ended };
  }

  async close() {
    if (this.firefox) await closeFirefox(this.firefox.browser);
    await this.server?.close();
  }
}

async function main() {
  let o;
  try {
    o = parseArgs(process.argv.slice(2));
    if (!fs.existsSync(o.module)) throw new Error(`${o.module} does not exist`);
  } catch (e) {
    log(e.message);
    return 2;
  }
  const say = (answer) => { process.stdout.write(`${JSON.stringify(answer)}\n`); };
  const browser = new Browser(o);
  try {
    const first = await browser.open();
    if (o.serve) say(first);
    if (first.skipped) {
      log(`skipped: ${first.skipped}`);
      return SKIP;
    }
    if (!o.serve) {
      log(JSON.stringify(first.report));
      warnStaleShaders(filesOf(o.args, o.backend).inputs);
      return (await browser.run(o.args, (line) => { (line.err ? process.stderr : process.stdout).write(`${line.text}\n`); })).code;
    }
    let warned = false;
    for await (const line of readline.createInterface({ input: process.stdin })) {
      const { args } = JSON.parse(line);
      if (!warned) warnStaleShaders(filesOf(args, o.backend).inputs);
      warned = true;
      const answer = await browser.run(args);
      say(answer);
      if (answer.ended) return answer.code;
    }
    return 0;
  } catch (e) {
    log(e.message);
    return e instanceof TimeoutError ? TIMEOUT : 1;
  } finally {
    await browser.close();
  }
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  process.exitCode = await main();
  process.stdin.destroy(); // --serve: an open stdin would keep this process alive
}
