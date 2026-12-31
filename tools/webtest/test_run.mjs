// The browser harness (plan F10 Task 12a), with the installed Firefox and the program web_test_program of a web build:
//
//   python scripts/run_medium.py --timeout 900 --temp build/f10/tmp -- node --test "tools/webtest/test_*.mjs"
//
// ENG_WEB_TEST_PROGRAM names the program (its .js file); default: the one in build/web-webgpu or build/web-webgl2. A missing
// program, Puppeteer or Firefox fails the tests: nothing is skipped here.
import assert from 'node:assert/strict';
import { execFile, spawn } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import test from 'node:test';
import { fileURLToPath } from 'node:url';
import { promisify } from 'node:util';
import { enter } from './harness.js';
import { MODES } from './launch.mjs';
import { exitCode, judge, parseArgs, staleShaders, TextOrder } from './run.mjs';

const HERE = path.dirname(fileURLToPath(import.meta.url));
const BUILDS = ['web-webgpu', 'web-webgl2'].map((d) => path.join(HERE, '..', '..', 'build', d, 'tests', 'unit', 'web_test_program.js'));

function program() {
  const file = process.env.ENG_WEB_TEST_PROGRAM ?? BUILDS.find((f) => fs.existsSync(f));
  assert.ok(file && fs.existsSync(file), `web_test_program.js not found (${file ?? BUILDS.join(', ')}): cmake --build build/web-webgpu --target web_test_program`);
  return file;
}

// { child, done }: done = { code, stdout, stderr }.
function start(options, args) {
  const child = spawn(process.execPath, [path.join(HERE, 'run.mjs'), '--module', program(), '--backend', 'webgl2', ...options, '--', ...args]);
  const r = { code: null, stdout: '', stderr: '' };
  child.stdout.setEncoding('utf8').on('data', (d) => { r.stdout += d; });
  child.stderr.setEncoding('utf8').on('data', (d) => { r.stderr += d; });
  const done = new Promise((resolve) => { child.on('close', (code) => resolve({ ...r, code })); });
  return { child, r, done };
}
const run = (options, ...args) => start(options, args).done;

const report = (r) => JSON.parse(/^web: (\{.*\})$/m.exec(r.stderr)?.[1] ?? assert.fail(`no report line in: ${r.stderr}`));

function temp(t) {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'webrun-'));
  t.after(() => fs.rmSync(dir, { recursive: true }));
  return dir;
}

// [{ pid, parent, begin }] of every process. `begin` tells a process from a later one with the same id.
async function processes() {
  const list = process.platform === 'win32'
    ? await promisify(execFile)('powershell', ['-NoProfile', '-Command',
      'Get-CimInstance Win32_Process | ForEach-Object { "$($_.ProcessId) $($_.ParentProcessId) $($_.CreationDate.Ticks)" }'], { maxBuffer: 1 << 24 })
    : await promisify(execFile)('ps', ['-eo', 'pid=,ppid=,lstart=']);
  return list.stdout.split('\n').map((l) => /^\s*(\d+)\s+(\d+)\s*(.*?)\s*$/.exec(l)).filter(Boolean)
    .map(([, pid, parent, begin]) => ({ pid: Number(pid), parent: Number(parent), begin }));
}

// Windows keeps the id of an ended parent and uses ids again, so a process that is older than its "parent" is a foreign one.
const olderThan = (a, b) => process.platform === 'win32' && BigInt(a.begin) < BigInt(b.begin);

async function processTree(root) {
  const all = await processes();
  const found = all.filter((p) => p.pid === root);
  for (const p of found) found.push(...all.filter((c) => c.parent === p.pid && !olderThan(c, p) && !found.includes(c)));
  return found;
}

// Those of `list` that still run. Windows lists an ended process until its memory is freed (seconds on a busy machine), so
// the list alone would name dead ones; the signal alone would name a new process with the id of an old one.
async function running(list) {
  const left = list.filter(({ pid }) => { try { return process.kill(pid, 0); } catch (e) { return e.code !== 'ESRCH'; } });
  if (!left.length) return left;
  const now = await processes();
  return left.filter((p) => now.some((q) => q.pid === p.pid && q.begin === p.begin));
}

test('command line', () => {
  const a = parseArgs(['--module', 'a.js', '--backend', 'webgpu', '--assets', 'x', '--assets', 'y', '--out', 'o', '--timeout', '5', '--', 'p', '--out', 'q']);
  assert.deepEqual([a.modes, a.assets, a.out, a.timeout, a.args], [MODES, ['x', 'y'], 'o', 5, ['p', '--out', 'q']]);
  const base = ['--module', 'a.js', '--backend', 'webgl2'];
  assert.deepEqual(parseArgs([...base, '--mode', MODES[1]]).modes, [MODES[1]]);
  assert.throws(() => parseArgs(['--backend', 'webgpu']), /--module/);
  assert.throws(() => parseArgs(['--module', 'a.js']), /--backend/);
  assert.throws(() => parseArgs(['--module', 'a.js', '--backend', 'vulkan']), /--backend/);
  assert.throws(() => parseArgs([...base, '--mode', 'chrome']), /unknown mode/);
  assert.throws(() => parseArgs([...base, '--timeout', '0']), /--timeout/);
  assert.throws(() => parseArgs([...base, 'stray']), /stray/);
});

test('a missing or a software adapter is refused', () => {
  assert.equal(judge('webgpu', { isFallbackAdapter: false }), null);
  assert.match(judge('webgpu', { isFallbackAdapter: true }), /software/);
  assert.match(judge('webgpu', { isFallbackAdapter: null }), /no WebGPU adapter/);
  assert.equal(judge('webgl2', { renderer: 'ANGLE (NVIDIA, NVIDIA GeForce RTX 3070 Ti Direct3D11 vs_5_0 ps_5_0)' }), null);
  assert.match(judge('webgl2', { renderer: 'ANGLE (Microsoft, Microsoft Basic Render Driver Direct3D11 vs_5_0 ps_5_0)' }), /software/);
  assert.match(judge('webgl2', { renderer: null }), /no WebGL2/);
});

test('an exit code of 0 needs a program that ended without an error', () => {
  assert.equal(exitCode({ code: 0, errors: [] }), 0);
  assert.equal(exitCode({ code: 4, errors: [] }), 4);
  assert.equal(exitCode({ code: 4, errors: ['lost'] }), 4);
  assert.equal(exitCode({ code: 0, errors: ['lost'] }), 1);
  assert.equal(exitCode({ code: null, errors: ['trap'] }), 1);
  assert.equal(exitCode({ code: null, errors: [] }), 1); // main went back to the event loop
});

test('text that arrives out of order is written in order, and nothing is lost', () => {
  const lines = [];
  const order = new TextOrder((l) => lines.push(l.text));
  for (const seq of [1, 0, 3, 5]) order.add({ seq, text: String(seq) });
  assert.deepEqual(lines, ['0', '1']);
  order.flush(); // the page is gone: 2 and 4 do not come
  assert.deepEqual(lines, ['0', '1', '3', '5']);
});

test('shaders that are older than their sources are named', (t) => {
  const dir = temp(t);
  const sources = path.join(dir, 'src');
  fs.mkdirSync(path.join(sources, 'sub'), { recursive: true });
  const pack = path.join(dir, 'wgsl.shaderpack'), hlsl = path.join(sources, 'sub', 'a.hlsli');
  for (const f of [pack, hlsl]) fs.writeFileSync(f, '');
  fs.utimesSync(hlsl, 1000, 1000);
  fs.utimesSync(pack, 2000, 2000);
  assert.equal(staleShaders(pack, [sources]), null);
  fs.utimesSync(hlsl, 3000, 3000);
  assert.match(staleShaders(pack, [sources]), /wgsl\.shaderpack is older than .*a\.hlsli.*build the targets shaders and rhi_test_shaders/);
});

test('the module is entered once', async () => {
  let calls = 0;
  const module = { callMain: async (args) => { calls += 1; return args.length; } };
  const first = enter(module, ['a', 'b']);
  await assert.rejects(enter(module, []), /once/); // also while the first call is suspended
  assert.equal(await first, 2);
  await assert.rejects(enter(module, []), /once/);
  assert.equal(calls, 1);
});

test('the exit code of the program comes back, with its output and the browser report', async () => {
  const r = await run([], 'exit', '4', 'a b', '"ü"', '%s');
  assert.equal(r.code, 4, r.stderr);
  assert.equal(r.stdout, 'argument: a b\nargument: "ü"\nargument: %s\nno newline at the end\n');
  assert.match(r.stderr, /^to stderr$/m);
  const id = report(r);
  assert.match(id.firefox, /^firefox\/\d+/i);
  assert.equal(id.backend, 'webgl2');
  assert.equal(id.mode, MODES[0]);
  assert.equal(judge('webgl2', id), null);
  assert.ok(id.limits.MAX_TEXTURE_IMAGE_UNITS >= 16);
});

test('WebGPU runs report a hardware adapter and its limits', async () => {
  const r = await run(['--backend', 'webgpu'], 'exit', '0');
  assert.equal(r.code, 0, r.stderr);
  const id = report(r);
  assert.equal(id.isFallbackAdapter, false);
  assert.ok(id.limits.maxSampledTexturesPerShaderStage >= 16);
  assert.equal(judge('webgl2', id), null); // the renderer string names the GPU (D9 = A)
});

test('500 lines arrive complete and in order', async () => {
  const r = await run([], 'lines');
  assert.equal(r.code, 0, r.stderr);
  assert.equal(r.stdout, Array.from({ length: 500 }, (_, i) => `line ${i}\n`).join(''));
});

test('a trap is exit 1 with its stack', async () => {
  const r = await run([], 'trap');
  assert.equal(r.code, 1, r.stderr);
  assert.equal(r.stdout, 'before the trap\n');
  assert.match(r.stderr, /RuntimeError: unreachable/);
  assert.match(r.stderr, /trapHere/);
});

test('an exception that nobody catches is exit 1 with its text', async () => {
  const r = await run([], 'throw');
  assert.equal(r.code, 1, r.stderr);
  assert.match(r.stderr, /std::runtime_error.*nobody catches this/);
});

test('an error in a callback fails a program that ends with 0', async () => {
  const r = await run([], 'callback');
  assert.equal(r.code, 1, r.stderr);
  assert.match(r.stderr, /lost in a callback/);
});

test('files go in and come out at the paths of the host', async (t) => {
  const dir = temp(t);
  const assets = path.join(dir, 'assets');
  const out = path.join(dir, 'out');
  fs.mkdirSync(path.join(assets, 'sub'), { recursive: true });
  const data = Buffer.from(Array.from({ length: 70000 }, (_, i) => (i * 7) & 255));
  fs.writeFileSync(path.join(assets, 'sub', 'a #%.bin'), data);
  const unix = (p) => p.replaceAll('\\', '/');
  const r = await run(['--assets', assets, '--out', out], 'copy', unix(path.join(assets, 'sub', 'a #%.bin')), unix(path.join(out, 'new', 'b #%.bin')));
  assert.equal(r.code, 0, r.stderr);
  assert.ok(fs.readFileSync(path.join(out, 'new', 'b #%.bin')).equals(data));
  assert.deepEqual(fs.readdirSync(out), ['new']); // not the assets
});

test('--assets takes one file too, without the files beside it', async (t) => {
  const dir = temp(t);
  const file = path.join(dir, 'one.bin'), other = path.join(dir, 'other.bin');
  for (const f of [file, other]) fs.writeFileSync(f, 'x');
  const out = path.join(dir, 'out');
  const unix = (p) => p.replaceAll('\\', '/');
  const copy = (from) => run(['--assets', file, '--out', out], 'copy', unix(from), unix(path.join(out, 'a')));
  const r = await copy(file);
  assert.equal(r.code, 0, r.stderr);
  assert.equal(fs.readFileSync(path.join(out, 'a'), 'utf8'), 'x');
  assert.match((await copy(other)).stderr, /cannot read/);
});

test('after a timeout: exit 124, the output so far, no process and no profile left', async () => {
  const { child, r, done } = start(['--timeout', '60'], ['hang']);
  while (!r.stdout.includes('before the hang') && child.exitCode === null) await new Promise((resolve) => { setTimeout(resolve, 100); });
  const alive = await processTree(child.pid);
  const result = await done;
  assert.equal(result.code, 124, result.stderr);
  assert.match(result.stderr, /timeout: 60 s/);
  assert.doesNotMatch(result.stderr, /PID/); // Puppeteer ends this Firefox with taskkill
  assert.equal(result.stdout, 'before the hang\n');
  assert.ok(alive.length >= 4, `run.mjs and Firefox with its content processes: ${JSON.stringify(alive)}`);
  assert.deepEqual(await running(alive), []);
  assert.equal(fs.existsSync(report(result).profile), false);
});

test('a Firefox that ends during the run is exit 1', async () => {
  const { child, r, done } = start([], ['hang']);
  while (!r.stdout.includes('before the hang') && child.exitCode === null) await new Promise((resolve) => { setTimeout(resolve, 100); });
  const alive = await processTree(child.pid);
  for (const p of alive) if (p.pid !== child.pid) { try { process.kill(p.pid); } catch { /* ended */ } }
  const result = await done;
  assert.equal(result.code, 1, result.stderr);
  assert.match(result.stderr, /Firefox ended during the run/);
  assert.deepEqual(await running(alive), []);
  assert.equal(result.stdout, 'before the hang\n');
});

test('a second run does not use the profile again', async () => {
  const runs = [await run([], 'cookie'), await run([], 'cookie')];
  for (const r of runs) {
    assert.equal(r.code, 0, r.stderr);
    assert.equal(r.stdout, 'cookie: none\n');
    assert.ok(report(r).profile.startsWith(os.tmpdir()), report(r).profile); // not a profile of the user
    assert.equal(fs.existsSync(report(r).profile), false);
  }
  assert.notEqual(report(runs[0]).profile, report(runs[1]).profile);
});

test('77 with the reason without Firefox, 2 for a usage error', async () => {
  const none = await run(['--firefox', path.join(HERE, 'no-such-firefox.exe')], 'exit', '0');
  assert.equal(none.code, 77);
  assert.match(none.stderr, /skipped: Firefox not found/);
  const usage = await run(['--module', 'no-such-module.js'], 'exit', '0');
  assert.equal(usage.code, 2);
  assert.match(usage.stderr, /no-such-module\.js/);
});
