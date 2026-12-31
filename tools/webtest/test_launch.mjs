// node --test tools/webtest/test_launch.mjs   (no browser, no puppeteer needed)
import assert from 'node:assert/strict';
import { EventEmitter } from 'node:events';
import fs from 'node:fs/promises';
import http from 'node:http';
import net from 'node:net';
import os from 'node:os';
import path from 'node:path';
import test from 'node:test';
import { CrashError, guard, MODES, prefsOf, serve } from './launch.mjs';
import { capsFile, judgeWebgl2, judgeWebgpu, parseArgs, probe } from './probe.mjs';

test('prefs', () => {
  assert.equal(prefsOf('headless-gpu-process')['layers.gpu-process.allow-headless'], true);
  assert.equal(prefsOf('headless-in-parent')['dom.webgpu.allow-in-parent'], true);
  assert.equal(prefsOf('headed-offscreen')['layers.gpu-process.allow-headless'], undefined);
  assert.throws(() => prefsOf('chrome'), /unknown mode/);
});

test('every mode refuses a software adapter, and each headless mode sets only its own switch', () => {
  assert.deepEqual(MODES, ['headless-gpu-process', 'headless-in-parent', 'headed-offscreen']);
  for (const mode of MODES) assert.equal(prefsOf(mode)['dom.webgpu.testing.assert-hardware-adapter'], true, mode);
  assert.equal(prefsOf('headless-gpu-process')['dom.webgpu.allow-in-parent'], undefined);
  assert.equal(prefsOf('headless-in-parent')['layers.gpu-process.allow-headless'], undefined);
  assert.equal(prefsOf('headed-offscreen')['dom.webgpu.allow-in-parent'], undefined);
});

test('serve: files below the root, routes, nothing outside the root', async () => {
  const dir = await fs.mkdtemp(path.join(os.tmpdir(), 'webtest-'));
  const root = path.join(dir, 'root');
  await fs.mkdir(root);
  await fs.writeFile(path.join(root, 'a.html'), '<p>a');
  await fs.writeFile(path.join(root, 'b.wasm'), 'b');
  await fs.writeFile(path.join(dir, 'secret.txt'), 'secret');
  const server = await serve(root, { '/hello': () => ({ type: 'text/plain', body: 'hi' }) });
  // Not fetch(): it removes the dot segments before it sends the request.
  const get = (target) => new Promise((resolve, reject) => {
    const { hostname, port } = new URL(server.url);
    http.get({ hostname, port, path: target, agent: false }, (res) => {
      let body = '';
      res.on('data', (d) => { body += d; }).on('end', () => resolve({ status: res.statusCode, type: res.headers['content-type'], body }));
    }).on('error', reject);
  });
  try {
    assert.match(server.url, /^http:\/\/127\.0\.0\.1:\d+$/);
    assert.deepEqual(await get('/a.html'), { status: 200, type: 'text/html; charset=utf-8', body: '<p>a' });
    assert.equal((await get('/b.wasm')).type, 'application/wasm');
    assert.equal((await get('/hello')).body, 'hi');
    assert.equal((await get('/missing')).status, 404);
    for (const target of ['/../secret.txt', '/..%2fsecret.txt', '/..%5csecret.txt']) {
      const r = await get(target);
      assert.notEqual(r.status, 200, target);
      assert.doesNotMatch(r.body, /secret/);
    }
  } finally {
    await server.close();
    await fs.rm(dir, { recursive: true });
  }
});

const goodGpu = () => ({
  stage: 'done', error: null, uncapturedErrors: [], adapter: { info: { isFallbackAdapter: false } },
  pixels: { corner: [255, 128, 64, 255], triangle: [0, 255, 0, 255] },
});

test('serve: another port when the system gives one that Firefox blocks', async (t) => {
  const real = net.Server.prototype.address;
  let calls = 0;
  t.mock.method(net.Server.prototype, 'address', function address() {
    const a = real.call(this);
    return ++calls <= 2 ? { ...a, port: [3659, 6000][calls - 1] } : a;
  });
  const server = await serve('.', { '/hello': () => ({ type: 'text/plain', body: 'hi' }) });
  t.after(() => server.close());
  assert.doesNotMatch(server.url, /:(3659|6000)$/);
  assert.equal(await (await fetch(`${server.url}/hello`)).text(), 'hi');
});

test('WebGPU verdict', () => {
  assert.equal(judgeWebgpu(goodGpu()), null);
  assert.equal(judgeWebgpu({ ...goodGpu(), pixels: { corner: [254, 127, 65, 255], triangle: [0, 255, 0, 255] } }), null);
  assert.match(judgeWebgpu({ ...goodGpu(), pixels: { corner: [255, 126, 64, 255], triangle: [0, 255, 0, 255] } }), /pixel \(0,0\)/);
  // The clear alone does not prove that a pipeline works.
  assert.match(judgeWebgpu({ ...goodGpu(), pixels: { corner: [255, 128, 64, 255], triangle: [255, 128, 64, 255] } }), /triangle/);
  assert.match(judgeWebgpu({ stage: 'requestAdapter', error: 'no adapter' }), /requestAdapter: no adapter/);
  assert.match(judgeWebgpu({ ...goodGpu(), uncapturedErrors: ['bad'] }), /uncaptured.*bad/);
  assert.match(judgeWebgpu({ ...goodGpu(), adapter: { info: { isFallbackAdapter: true } } }), /software/);
  // A browser that does not report the flag has not proved anything.
  assert.match(judgeWebgpu({ ...goodGpu(), adapter: { info: {} } }), /isFallbackAdapter/);
});

test('WebGL2 verdict', () => {
  const good = { stage: 'done', error: null, unmaskedRenderer: 'ANGLE (NVIDIA, NVIDIA GeForce RTX 3070 Ti Direct3D11 vs_5_0 ps_5_0)',
    pixels: { corner: [255, 128, 64, 255], triangle: [0, 255, 0, 255] } };
  assert.equal(judgeWebgl2(good), null);
  assert.match(judgeWebgl2({ ...good, unmaskedRenderer: 'ANGLE (Microsoft, Microsoft Basic Render Driver Direct3D11 vs_5_0 ps_5_0)' }), /software/);
  assert.match(judgeWebgl2({ ...good, unmaskedRenderer: null }), /renderer/);
  assert.match(judgeWebgl2({ stage: 'getContext', error: 'null' }), /getContext: null/);
});

test('the gate mode is the first PASS in the order of MODES', () => {
  const run = (mode, error) => ({ mode, error, report: { stage: 'done', adapter: { info: { vendor: mode } } } });
  const file = capsFile('webgpu', { firefox: '162' }, [run(MODES[0], 'boom'), run(MODES[1], null), run(MODES[2], null)]);
  assert.equal(file.gateMode, MODES[1]);
  assert.deepEqual(file.modes.map((m) => m.result), ['FAIL', 'PASS', 'PASS']);
  assert.equal(file.modes[0].error, 'boom');
  assert.equal(file.report.adapter.info.vendor, MODES[1]);
  const none = capsFile('webgpu', {}, [run(MODES[0], 'boom')]);
  assert.equal(none.gateMode, null);
  assert.equal(none.report, null);
});

test('command line', () => {
  assert.deepEqual(parseArgs(['--all', '--out', 'x']).modes, MODES);
  assert.deepEqual(parseArgs(['--mode', 'headless-in-parent', '--api', 'webgl2']).apis, ['webgl2']);
  assert.throws(() => parseArgs([]), /--all or --mode/);
  assert.throws(() => parseArgs(['--mode', 'chrome']), /unknown mode/);
  assert.throws(() => parseArgs(['--all', '--bogus']), /--bogus/);
});

test('a page that does not load is a FAIL with its own error, not an unhandled rejection', async () => {
  const launch = async () => {
    const browser = new EventEmitter();
    browser.newPage = async () => ({ on() {}, goto: async () => { throw new Error('NS_ERROR_CONNECTION_REFUSED'); } });
    browser.close = async () => { browser.emit('disconnected'); };
    browser.process = () => ({ exitCode: 0 });
    return { browser, version: 'firefox/0', window: null };
  };
  const run = await probe('webgpu', MODES[0], undefined, 'http://127.0.0.1:9', launch);
  await new Promise((resolve) => { setImmediate(resolve); });
  assert.equal(run.error, 'browser: NS_ERROR_CONNECTION_REFUSED');
  assert.equal(run.report, null);
});

test('the end of Firefox is the reason, also when the open call is rejected before the event', async () => {
  const never = new Promise(() => {});
  const closed = () => Promise.reject(new Error('Protocol error: Target closed'));
  let browser = new EventEmitter();
  let guarded = guard(browser, 'the check');
  const call = guarded(closed(), never);
  setTimeout(() => browser.emit('disconnected'), 50);
  await assert.rejects(call, (e) => e instanceof CrashError && e.message === 'Firefox ended during the check (crash)');
  await assert.rejects(guarded(never, never), CrashError); // every later call too
  browser = new EventEmitter();
  guarded = guard(browser, 'the check', 20);
  await assert.rejects(guarded(closed(), never), /Target closed/); // Firefox runs: the error of the call
  await assert.rejects(guarded(Promise.reject(new Error('page error')), never), /page error/);
  await assert.rejects(guarded(never, Promise.reject(new Error('timeout'))), /timeout/);
  assert.equal(await guarded(Promise.resolve(3), never), 3);
});

test('every runner takes its calls through guard()', async () => {
  for (const file of ['run.mjs', 'shader_check.mjs', 'webheadless.mjs']) {
    const text = await fs.readFile(new URL(file, import.meta.url), 'utf8');
    assert.match(text, /guard\(browser, /, file);
    assert.doesNotMatch(text, /'disconnected', /, file);
  }
});
