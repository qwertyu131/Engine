// What wgsl_check.mjs and glsl_check.mjs share (plan F10 Task 6): the reader of a .shaderpack and one page in Firefox.
import fs from 'node:fs';
import { parseArgs as parse } from 'node:util';
import { closeFirefox, firefoxPath, launchFirefox, MODES, prefsOf, serve } from './launch.mjs';
import { judge } from './run.mjs';

const SKIP = 77, TIMEOUT = 124;
const HEADER = 32, ENTRY = 48; // scripts/pack_shaders.py, format v1
const STAGES = ['vs', 'fs', 'cs'];

/** The modules of a pack: [{ shader, entry, key, stage, source }]. target: its id in the header. Throws for another file. */
export function readPack(bytes, target) {
  if (bytes.length < HEADER || bytes.toString('latin1', 0, 8) !== 'ENGSPACK') throw new Error('not a .shaderpack');
  if (bytes.readUInt32LE(8) !== 1) throw new Error(`version ${bytes.readUInt32LE(8)}, expected 1`);
  if (bytes.readUInt32LE(16) !== target) throw new Error(`target ${bytes.readUInt32LE(16)}, expected ${target}`);
  if (bytes.readBigUInt64LE(24) !== BigInt(bytes.length)) throw new Error('truncated');
  const strings = bytes.readUInt32LE(20);
  const name = (at) => bytes.toString('utf8', strings + at, bytes.indexOf(0, strings + at));
  return Array.from({ length: bytes.readUInt32LE(12) }, (_, i) => {
    const e = HEADER + ENTRY * i;
    const blob = Number(bytes.readBigUInt64LE(e + 16)), size = Number(bytes.readBigUInt64LE(e + 24));
    return { shader: name(bytes.readUInt32LE(e)), entry: name(bytes.readUInt32LE(e + 4)), key: name(bytes.readUInt32LE(e + 8)),
      stage: STAGES[bytes.readUInt32LE(e + 12)], source: bytes.toString('utf8', blob, blob + size) };
  });
}

/** The programs of the engine: [{ vs, fs }]. PSx is drawn with VSx when there is one, else with VSMain (ibl PSCharlie).
 *  Throws when a module is in no program. */
export function pairs(modules) {
  const id = (m, entry) => `${m.shader}/${m.key}/${entry}`;
  const vertex = new Map(modules.filter((m) => m.stage === 'vs').map((m) => [id(m, m.entry), m]));
  const programs = modules.filter((m) => m.stage === 'fs').map((fs_) => {
    const vs = vertex.get(id(fs_, fs_.entry.replace(/^PS/, 'VS'))) ?? vertex.get(id(fs_, 'VSMain'));
    return { vs, fs: fs_ };
  });
  const used = new Set(programs.flatMap(({ vs, fs: f }) => (vs ? [vs, f] : [])));
  const alone = modules.filter((m) => !used.has(m)).map((m) => id(m, m.entry));
  if (alone.length) throw new Error(`in no program: ${alone.join(', ')}`);
  return programs;
}

export function parseArgs(argv) {
  const { values } = parse({ args: argv, options: { pack: { type: 'string' }, mode: { type: 'string', default: 'auto' },
    timeout: { type: 'string', default: '1800' }, firefox: { type: 'string' } } });
  if (!values.pack) throw new Error('--pack <file.shaderpack> is missing');
  if (values.mode !== 'auto') prefsOf(values.mode); // throws for an unknown mode
  const timeout = Number(values.timeout);
  if (!(timeout > 0 && timeout < 2 ** 31 / 1000)) throw new Error('--timeout must be a number of seconds > 0');
  return { ...values, timeout, modes: values.mode === 'auto' ? MODES : [values.mode] };
}

class TimeoutError extends Error {}
class CrashError extends Error {}

/** Runs `check(call)` on a page of the first mode with the hardware adapter; call(fn, ...args) runs fn in the page.
 *  check returns the number of errors. Resolves to the exit code: 0 no error, 1 errors or a dead Firefox, 2 a usage error,
 *  77 = not run (no Firefox or no hardware adapter, with the reason), 124 = timeout. */
export async function runCheck({ argv, backend, target, prepare, check }) {
  const log = (text) => process.stderr.write(`web: ${text}\n`);
  let options, input;
  try {
    options = parseArgs(argv);
    const modules = readPack(fs.readFileSync(options.pack), target);
    if (!modules.length) throw new Error('the pack is empty');
    input = prepare(modules);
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
  const server = await serve(import.meta.dirname);
  let timer;
  const limit = new Promise((_, reject) => {
    timer = setTimeout(() => reject(new TimeoutError(`timeout: ${options.timeout} s`)), options.timeout * 1000);
  });
  limit.catch(() => {});
  try {
    const reasons = [];
    for (const mode of options.modes) {
      const { browser, version, pid } = await launchFirefox({ mode, exe: options.firefox });
      const gone = new Promise((_, reject) => { browser.once('disconnected', () => reject(new CrashError('Firefox ended during the check (crash)'))); });
      gone.catch(() => {});
      const guarded = (promise) => Promise.race([promise, gone, limit]);
      try {
        const page = await guarded(browser.newPage());
        await guarded(page.goto(`${server.url}/harness.html`, { waitUntil: 'load' }));
        let id;
        try {
          id = await guarded(page.evaluate(async (b) => (await import('/harness.js')).identity(b), backend));
        } catch (e) {
          if (backend !== 'webgpu' || !(e instanceof CrashError)) throw e;
          reasons.push(`${mode}: Firefox ended at the request for an adapter`); // that is how it refuses a software adapter
          continue;
        }
        const { spawnargs } = browser.process();
        log(JSON.stringify({ firefox: version, mode, backend, ...id, pid, profile: spawnargs[spawnargs.indexOf('--profile') + 1] }));
        const reason = judge(backend, id);
        if (!reason) return await check((fn, ...args) => guarded(page.evaluate(fn, ...args)), input) ? 1 : 0;
        reasons.push(`${mode}: ${reason}`);
      } finally {
        await closeFirefox(browser);
      }
    }
    log(`skipped: no hardware adapter for ${backend} (${reasons.join('; ')})`);
    return SKIP;
  } catch (e) {
    log(e.message);
    return e instanceof TimeoutError ? TIMEOUT : 1;
  } finally {
    clearTimeout(timer);
    await server.close();
  }
}
