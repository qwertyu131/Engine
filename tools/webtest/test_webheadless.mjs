// The browser runner of the golden driver (plan F10 Task 15), with the installed Firefox and headless of a web build:
//
//   python scripts/run_medium.py --timeout 900 --temp build/f10/tmp -- node --test tools/webtest/test_webheadless.mjs
//
// ENG_WEB_HEADLESS names the program (headless.js); default: the one in build/web-webgpu or build/web-webgl2. A missing
// program, Puppeteer or Firefox fails the tests. Only the CPU backend renders here, so no shader pack is needed.
import assert from 'node:assert/strict';
import { execFileSync, spawn } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import readline from 'node:readline';
import test from 'node:test';
import { fileURLToPath } from 'node:url';
import { filesOf, parseArgs } from './webheadless.mjs';

const HERE = path.dirname(fileURLToPath(import.meta.url));
const REPO = path.join(HERE, '..', '..');
const BUILDS = ['web-webgpu', 'web-webgl2'].map((d) => path.join(REPO, 'build', d, 'apps', 'headless', 'headless.js'));
const PATTERN = ['--backend', 'cpu', '--scene', 'builtin:test-pattern'];

function program() {
  const file = process.env.ENG_WEB_HEADLESS ?? BUILDS.find((f) => fs.existsSync(f));
  assert.ok(file && fs.existsSync(file), `headless.js not found (${file ?? BUILDS.join(', ')}): cmake --build build/web-webgpu --target headless`);
  return file;
}

function temp(t) {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'webheadless-'));
  t.after(() => fs.rmSync(dir, { recursive: true }));
  return dir;
}

function start(options, env = {}) {
  const child = spawn(process.execPath, [path.join(HERE, 'webheadless.mjs'), '--module', program(), ...options], { env: { ...process.env, ...env } });
  const r = { stderr: '', lines: readline.createInterface({ input: child.stdout })[Symbol.asyncIterator]() };
  child.stderr.setEncoding('utf8').on('data', (d) => { r.stderr += d; });
  const done = new Promise((resolve) => { child.on('close', (code) => resolve(code)); });
  const next = async () => { const l = await r.lines.next(); return l.done ? null : JSON.parse(l.value); };
  return { child, r, done, next, ask: (args) => { child.stdin.write(`${JSON.stringify({ args })}\n`); return next(); } };
}

// The width and the height of a PNG file.
function pngSize(file) {
  const b = fs.readFileSync(file);
  assert.equal(b.subarray(1, 4).toString(), 'PNG');
  return [b.readUInt32BE(16), b.readUInt32BE(20)];
}

test('command line', () => {
  const a = parseArgs(['--module', 'h.js', '--timeout', '5', '--', '--backend', 'webgl2', '--scene', 'x.glb']);
  assert.deepEqual([a.backend, a.timeout, a.args], ['webgl2', 5, ['--backend', 'webgl2', '--scene', 'x.glb']]);
  assert.equal(parseArgs(['--module', 'h.js', '--', '--backend', 'gles']).backend, 'webgl2');
  assert.equal(parseArgs(['--module', 'h.js', '--', '--backend', 'webgpu']).backend, 'webgpu');
  assert.equal(parseArgs(['--module', 'h.js', '--serve', '--backend', 'webgpu']).serve, true);
  assert.equal(parseArgs(['--module', 'h.js', '--report-timeout', '7', '--']).reportTimeout, 7);
  assert.ok(a.reportTimeout > 0); // there is always one
  assert.throws(() => parseArgs(['--module', 'h.js', '--report-timeout', '0', '--']), /--report-timeout/);
  assert.throws(() => parseArgs(['--module', 'h.js', '--serve']), /--backend/);
  assert.throws(() => parseArgs(['--module', 'h.js', '--serve', '--backend', 'gles']), /--backend/);
  assert.throws(() => parseArgs(['--serve', '--backend', 'webgpu']), /--module/);
  assert.throws(() => parseArgs(['--module', 'h.js', '--serve', '--backend', 'webgpu', '--', '--help']), /--serve/);
});

test('the files of a command line go in and out at the paths of the host', (t) => {
  const dir = temp(t);
  const at = (...p) => path.join(dir, ...p);
  const unix = (p) => p.replaceAll('\\', '/');
  for (const f of ['s/a b.gltf', 's/a b.bin', 's/tex/c.png', 'other/d.png', 'other/not used.png', 'x.ini', 'script.json',
    'cfg/DefaultEngine.ini', 'lib/wgsl.shaderpack', 'lib/glsl-es300.shaderpack', 'lib/spirv.shaderpack', 'sky.hdr',
    'assets/environments/E.hdr', 'assets/f02/cube_faces.png']) {
    fs.mkdirSync(path.dirname(at(f)), { recursive: true });
    fs.writeFileSync(at(f), '{}');
  }
  fs.writeFileSync(at('s', 'a b.gltf'), JSON.stringify({ buffers: [{ uri: 'a%20b.bin' }, {}], images: [{ uri: '../other/d.png' },
    { uri: 'data:image/png;base64,AA==' }, { uri: '../missing.png' }] }));
  const f = filesOf(['--backend', 'webgl2', '--scene', at('s', 'a b.gltf'), '--ini', at('x.ini'), '--interact', at('script.json'),
    '--config-dir', at('cfg'), '--shader-dir', at('lib'), '--asset-dir', at('assets'), '--cvar', `r.IBL.Environment=${at('sky.hdr')}`,
    '--warp', '--out', at('new', 'ü 1.png'), '--dump-caps', at('caps.json')], 'webgl2');
  assert.deepEqual(f.inputs.map((p) => unix(path.relative(dir, p))).sort(), ['assets/environments/E.hdr', 'assets/f02/cube_faces.png',
    'cfg/DefaultEngine.ini', 'lib/glsl-es300.shaderpack', 'other/d.png', 's/a b.bin', 's/a b.gltf', 's/tex/c.png', 'script.json', 'sky.hdr', 'x.ini']);
  assert.deepEqual(f.outputs, [at('new', 'ü 1.png'), at('caps.json')]);
  assert.deepEqual(f.args.slice(0, 4), ['--backend', 'gles', '--scene', unix(at('s', 'a b.gltf'))]);
  assert.ok(f.args.includes(`r.IBL.Environment=${unix(at('sky.hdr'))}`));
  assert.ok(f.args.every((a) => !a.includes('\\')), f.args.join(' '));
  // Without a scene file: the assets of the repository, a relative output, and no error for a file that is not there.
  const g = filesOf(['--backend', 'webgpu', '--scene', 'builtin:triangle', '--out', 'o.png', '--ini', at('none.ini')], 'webgpu');
  assert.deepEqual(g.args.slice(0, 4), ['--backend', 'webgpu', '--scene', 'builtin:triangle']);
  assert.deepEqual(g.outputs, [path.resolve('o.png')]);
  assert.ok(g.inputs.every((p) => p.startsWith(path.join(REPO, 'tests', 'assets'))), g.inputs.join(' '));
  assert.equal(g.args[g.args.indexOf('--asset-dir') + 1], unix(path.resolve(REPO, 'tests', 'assets')));
});

test('one case: the image, the output and the exit codes of headless', async (t) => {
  const out = path.join(temp(t), 'dir ü', 'a.png');
  const one = async (...args) => { const p = start(['--', ...args]); const code = await p.done; return { code, ...p.r }; };
  const ok = await one(...PATTERN, '--width', '40', '--height', '30', '--out', out);
  assert.equal(ok.code, 0, ok.stderr);
  assert.deepEqual(pngSize(out), [40, 30]);
  assert.match(ok.stderr, /^web: \{"firefox":"firefox\/\d+/m);
  assert.match(ok.stderr, /\[info\] wrote .*a\.png \(40x30/);
  const usage = await one('--backend', 'cpu', '--no-such-option', 'x');
  assert.equal(usage.code, 2, usage.stderr);
  assert.match(usage.stderr, /no-such-option/);
  const absent = await one('--backend', 'vulkan', '--scene', 'builtin:triangle', '--out', out);
  assert.equal(absent.code, 3, absent.stderr);
});

test('--serve: one Firefox, a new program for each case', async (t) => {
  const dir = temp(t);
  const p = start(['--serve', '--backend', 'webgl2']);
  const { report } = await p.next();
  assert.match(report.firefox, /^firefox\/\d+/i, p.r.stderr);
  assert.equal(report.backend, 'webgl2');
  assert.ok(report.renderer && report.mode && report.limits.MAX_TEXTURE_IMAGE_UNITS >= 16);
  const files = [];
  for (const [i, extra] of [[], ['--no-such-option', 'x'], []].entries()) {
    const file = path.join(dir, `${i}.png`);
    const a = await p.ask([...PATTERN, '--out', file, ...extra]);
    assert.deepEqual([a.code, a.ended, fs.existsSync(file)], [i === 1 ? 2 : 0, null, i !== 1], JSON.stringify(a));
    assert.match(a.stderr, i === 1 ? /no-such-option/ : new RegExp(`wrote .*${i}\\.png`));
    if (i !== 1) files.push(fs.readFileSync(file));
  }
  assert.ok(files[0].equals(files[1]));
  p.child.stdin.end();
  assert.equal(await p.done, 0, p.r.stderr);
  assert.equal(fs.existsSync(report.profile), false);
});

test('--serve: a Firefox that ends is the answer of the case, and the end of the runner', async (t) => {
  const p = start(['--serve', '--backend', 'webgl2']);
  const { report } = await p.next();
  const answer = p.ask([...PATTERN, '--width', '8192', '--height', '8192', '--out', path.join(temp(t), 'a.png')]);
  if (process.platform === 'win32') execFileSync('taskkill', ['/pid', String(report.pid), '/T', '/F']); // the Firefox of this test
  else process.kill(report.pid);
  const a = await answer;
  assert.match(a.ended, /Firefox ended/);
  assert.notEqual(a.code, 0);
  assert.equal(await p.done, 1, p.r.stderr);
  assert.equal(fs.existsSync(report.profile), false);
});

test('--serve: a case over its time limit ends the runner too', async (t) => {
  const p = start(['--serve', '--backend', 'webgl2', '--timeout', '0.001']);
  await p.next();
  const a = await p.ask([...PATTERN, '--out', path.join(temp(t), 'a.png')]);
  assert.deepEqual([a.code, a.ended], [124, 'timeout: 0.001 s']);
  assert.equal(await p.done, 124, p.r.stderr);
});

test('a browser that gives no report in time ends the runner, and Firefox with it', async (t) => {
  const dir = temp(t); // the profile of Firefox goes below TEMP
  const p = start(['--serve', '--backend', 'webgl2', '--report-timeout', '0.001'], { TEMP: dir, TMP: dir, TMPDIR: dir });
  assert.equal(await p.next(), null); // no report, and no "skipped": it is a failure
  assert.equal(await p.done, 124, p.r.stderr);
  assert.match(p.r.stderr, /^web: no report of the browser within 0\.001 s \(headless-gpu-process\)$/m);
  assert.deepEqual(fs.readdirSync(dir), []); // closeFirefox: the profile is deleted after the process ended
});

test('without Firefox: 77 with the reason', async () => {
  const p = start(['--serve', '--backend', 'webgpu', '--firefox', path.join(HERE, 'no-such-firefox.exe')]);
  assert.match((await p.next()).skipped, /Firefox not found/);
  assert.equal(await p.done, 77);
});
