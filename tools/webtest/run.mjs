// Runs a program of the web build in the installed Firefox as if it were a native one (plan F10 Task 12a):
//
//   python scripts/run_medium.py --timeout 900 --temp build/f10/tmp -- node tools/webtest/run.mjs \
//     --module build/web-webgpu/tests/unit/<program>.js --backend webgpu|webgl2 [--mode auto|<mode of launch.mjs>]
//     [--assets <dir or file>]... [--out <dir>] [--timeout <s>] [--firefox <exe>] -- <program arguments>
//
// The program is linked with eng_web_program() of cmake/WebTest.cmake. Its stdout and stderr are passed on line by line; the
// lines of this script start with "web: " and go to stderr, the first one is the report of the browser and its GPU.
//
// --assets  the file, or every file below the directory, is copied into the memory file system of the program, at its
//           absolute path
// --out     what the program wrote below this directory (absolute path) is copied back, also after a failure
// --timeout seconds for everything (default 300)
// --mode    auto (default): the first mode in which the hardware adapter is there
//
// Paths in the program arguments have to be absolute. "C:/x" works: it is below the working directory "/" of the program.
//
// Exit code: the program's. 1 also for a trap, an uncaught exception, an error in a callback and a Firefox that ended or did
// not start; 2 also for a usage error; 77 = no Firefox or no hardware adapter, with the reason; 124 = timeout.
import crypto from 'node:crypto';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { parseArgs as parse } from 'node:util';
import { answerFile, below, closeFirefox, firefoxPath, launchFirefox, MODES, prefsOf, serve } from './launch.mjs';
import { SOFTWARE } from './probe.mjs';

const HERE = path.dirname(fileURLToPath(import.meta.url));
const BACKENDS = ['webgpu', 'webgl2'];
const SKIP = 77, TIMEOUT = 124;
const log = (text) => process.stderr.write(`web: ${text}\n`);

export function parseArgs(argv) {
  const split = argv.includes('--') ? argv.indexOf('--') : argv.length;
  const { values } = parse({ args: argv.slice(0, split), options: {
    module: { type: 'string' }, backend: { type: 'string' }, mode: { type: 'string', default: 'auto' },
    assets: { type: 'string', multiple: true, default: [] }, out: { type: 'string' },
    timeout: { type: 'string', default: '300' }, firefox: { type: 'string' } } });
  if (!values.module) throw new Error('--module <file.js> is missing');
  if (!BACKENDS.includes(values.backend)) throw new Error(`--backend ${BACKENDS.join('|')} is missing or wrong`);
  if (values.mode !== 'auto') prefsOf(values.mode); // throws for an unknown mode
  const timeout = Number(values.timeout);
  if (!(timeout > 0 && timeout < 2 ** 31 / 1000)) throw new Error('--timeout must be a number of seconds > 0');
  return { ...values, timeout, modes: values.mode === 'auto' ? MODES : [values.mode], args: argv.slice(split + 1) };
}

// null = the hardware adapter is there, else the reason. id: identity() of harness.js.
export function judge(backend, id) {
  if (backend === 'webgpu') {
    if (id.isFallbackAdapter === null) return 'no WebGPU adapter';
    return id.isFallbackAdapter ? 'software adapter (isFallbackAdapter)' : null;
  }
  if (!id.renderer) return 'no WebGL2 context';
  return SOFTWARE.test(id.renderer) ? `software renderer: ${id.renderer}` : null;
}

// The exit code of a run. A program without an exit code did not finish, so it is a failure.
export function exitCode({ code, errors }) {
  return Number.isInteger(code) && !(errors.length && code === 0) ? code : 1;
}

// The lines of the program come in parallel requests; write() gets them in the order of their `seq`.
export class TextOrder {
  #next = 0;
  #waiting = new Map();
  constructor(write) { this.write = write; }
  add(line) {
    this.#waiting.set(line.seq, line);
    for (; this.#waiting.has(this.#next); ++this.#next) {
      this.write(this.#waiting.get(this.#next));
      this.#waiting.delete(this.#next);
    }
  }
  flush() { // nothing more comes: what is left, without the missing lines
    for (const seq of [...this.#waiting.keys()].sort((a, b) => a - b)) this.write(this.#waiting.get(seq));
    this.#waiting.clear();
  }
}

export const inMemory = (p) => { // "C:\a\b" -> "/C:/a/b"
  const s = path.resolve(p).replaceAll('\\', '/');
  return s.startsWith('/') ? s : `/${s}`;
};

async function body(req) {
  const parts = [];
  for await (const part of req) parts.push(part);
  return Buffer.concat(parts);
}

// The files themselves and every file below the directories.
export const filesBelow = (paths) => paths.flatMap((p) => (fs.statSync(p).isFile() ? [path.resolve(p)]
  : fs.readdirSync(p, { recursive: true, withFileTypes: true }).filter((e) => e.isFile()).map((e) => path.resolve(e.parentPath, e.name))));

const REPO = path.join(HERE, '..', '..');
const SHADER_SOURCES = [path.join(REPO, 'shaders'), path.join(REPO, 'scripts', 'compile_shaders.py')];
const TEST_SHADER_SOURCES = [path.join(REPO, 'tests', 'unit', 'rhi', 'shaders'), path.join(REPO, 'scripts', 'compile_shaders.py')];

// The web build does not compile shaders, so nothing else notices that the host build is older than the sources. A text for a
// warning (null = in order): a checkout can touch a file without a change of its content.
export function staleShaders(built, sources) {
  const time = (f) => fs.statSync(f).mtimeMs;
  const newest = filesBelow(sources).reduce((a, b) => (time(b) > time(a) ? b : a));
  return time(newest) <= time(built) ? null
    : `${built} is older than ${newest}: build the targets shaders and rhi_test_shaders of the host build`;
}

export function warnStaleShaders(files) {
  for (const f of files) {
    const name = path.basename(f);
    const sources = name.endsWith('.shaderpack') ? SHADER_SOURCES
      : name === '.stamp' && path.basename(path.dirname(f)) === 'shaders_rhi_test' ? TEST_SHADER_SOURCES : null;
    const stale = sources && staleShaders(f, sources);
    if (stale) log(`warning: ${stale}`);
  }
}

// The routes that harness.js uses for one program. o: { module, files, text: TextOrder, save(name, data) -> false when `name`
// is not allowed, finished(result) }.
export function programRoutes(base, o) {
  const ok = { type: 'text/plain', body: '' };
  return {
    [`${base}/module/`]: (req, name) => answerFile(path.dirname(o.module), name),
    [`${base}/asset/`]: (req, i) => answerFile(path.dirname(o.files[i]), path.basename(o.files[i])),
    [`${base}/text`]: async (req) => { o.text.add(JSON.parse(await body(req))); return ok; },
    [`${base}/out/`]: async (req, name) => (o.save(name, await body(req)) ? ok : { status: 403, type: 'text/plain', body: 'forbidden' }),
    [`${base}/result`]: async (req) => { o.finished(JSON.parse(await body(req))); return ok; },
  };
}

export function saveFile(file, data) {
  fs.mkdirSync(path.dirname(file), { recursive: true });
  fs.writeFileSync(file, data);
  return true;
}

// Starts the program on `page`, which is harness.html. It returns at once: the result comes to the server, so no time limit of
// the browser protocol applies. out: { dir } or { files }, paths of the host.
export const startProgram = (page, base, o, { dir = null, files = [] }) => page.evaluate(
  (config) => { import('/harness.js').then((m) => m.run(config)); },
  { base, module: path.basename(o.module), args: o.args, assets: o.files.map(inMemory), out: dir && inMemory(dir), outFiles: files.map(inMemory) });

export class TimeoutError extends Error {}
export class CrashError extends Error {}

// What a report says about the browser and its GPU. Throws a CrashError when Firefox ends at the request for an adapter.
export async function identify(page, { browser, version, pid }, mode, backend) {
  const id = await page.evaluate(async (b) => (await import('/harness.js')).identity(b), backend);
  const { spawnargs } = browser.process();
  return { firefox: version, mode, backend, ...id, pid, profile: spawnargs[spawnargs.indexOf('--profile') + 1] };
}

async function runProgram(o) {
  const files = filesBelow(o.assets);
  warnStaleShaders(files);
  const text = new TextOrder((l) => (l.err ? process.stderr : process.stdout).write(`${l.text}\n`));
  let finished;
  const result = new Promise((resolve) => { finished = resolve; });
  const base = `/${crypto.randomUUID()}`; // other pages of this machine cannot guess it
  const save = (name, data) => { const file = below(o.out, name); return file !== null && saveFile(file, data); };
  const server = await serve(HERE, programRoutes(base, { module: o.module, files, text, save, finished }));
  let timer;
  const limit = new Promise((_, reject) => { timer = setTimeout(() => reject(new TimeoutError(`timeout: ${o.timeout} s`)), o.timeout * 1000); });
  limit.catch(() => {});

  // { reason } = no hardware adapter in this mode, else { code }.
  const inMode = async (mode) => {
    const firefox = await launchFirefox({ mode, exe: o.firefox }); // it gives up after 90 s, also when --timeout is shorter
    const { browser } = firefox;
    const gone = new Promise((_, reject) => { browser.once('disconnected', () => reject(new CrashError('Firefox ended during the run (crash)'))); });
    gone.catch(() => {});
    const guarded = (promise) => Promise.race([promise, gone, limit]);
    try {
      const page = await guarded(browser.newPage());
      await guarded(page.goto(`${server.url}/harness.html`, { waitUntil: 'load' }));
      let id;
      try {
        id = await guarded(identify(page, firefox, mode, o.backend));
      } catch (e) {
        if (o.backend !== 'webgpu' || !(e instanceof CrashError)) throw e;
        return { reason: 'Firefox ended at the request for an adapter' }; // that is how it refuses a software adapter
      }
      log(JSON.stringify(id));
      const reason = judge(o.backend, id);
      if (reason) return { reason };
      await guarded(startProgram(page, base, { module: o.module, files, args: o.args }, { dir: o.out }));
      const r = await guarded(result);
      for (const e of r.errors) log(e);
      if (r.code === null && !r.errors.length) log('the program gave no exit code');
      return { code: exitCode(r) };
    } finally {
      await closeFirefox(browser);
    }
  };

  try {
    const reasons = [];
    for (const mode of o.modes) {
      const r = await inMode(mode);
      if (!r.reason) return r.code;
      reasons.push(`${mode}: ${r.reason}`);
    }
    log(`skipped: no hardware adapter for ${o.backend} (${reasons.join('; ')})`);
    return SKIP;
  } catch (e) {
    log(e.message);
    return e instanceof TimeoutError ? TIMEOUT : 1;
  } finally {
    text.flush();
    clearTimeout(timer);
    await server.close();
  }
}

async function main() {
  let options;
  try {
    options = parseArgs(process.argv.slice(2));
    for (const p of [options.module, ...options.assets]) if (!fs.existsSync(p)) throw new Error(`${p} does not exist`);
  } catch (e) {
    log(e.message);
    return 2;
  }
  try {
    firefoxPath(options.firefox);
  } catch (e) {
    log(`skipped: ${e.message}`);
    return SKIP;
  }
  return runProgram(options);
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) process.exitCode = await main();
