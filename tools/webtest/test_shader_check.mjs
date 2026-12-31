// node --test tools/webtest/test_shader_check.mjs   (no browser, no puppeteer needed)
import assert from 'node:assert/strict';
import test from 'node:test';
import { checkPrograms } from './glsl_check.mjs';
import { pairs, parseArgs, readPack } from './shader_check.mjs';
import { checkModules } from './wgsl_check.mjs';

// Format v1 as scripts/pack_shaders.py writes it, without the checksums.
function pack(target, modules) {
  const strings = [], blobs = [], entries = Buffer.alloc(48 * modules.length);
  const table = 32 + entries.length;
  const name = (s) => { const at = Buffer.concat(strings).length; strings.push(Buffer.from(`${s}\0`)); return at; };
  const names = modules.map((m) => [m.shader, m.entry, m.key].map(name));
  let pos = table + Buffer.concat(strings).length;
  modules.forEach((m, i) => {
    const blob = Buffer.from(m.source);
    names[i].forEach((at, k) => entries.writeUInt32LE(at, 48 * i + 4 * k));
    entries.writeUInt32LE(['vs', 'fs', 'cs'].indexOf(m.stage), 48 * i + 12);
    entries.writeBigUInt64LE(BigInt(pos), 48 * i + 16);
    entries.writeBigUInt64LE(BigInt(blob.length), 48 * i + 24);
    blobs.push(blob);
    pos += blob.length;
  });
  const header = Buffer.alloc(32);
  header.write('ENGSPACK', 'latin1');
  [1, modules.length, target, table].forEach((v, i) => header.writeUInt32LE(v, 8 + 4 * i));
  header.writeBigUInt64LE(BigInt(pos), 24);
  return Buffer.concat([header, entries, ...strings, ...blobs]);
}

const module = (shader, key, entry) => ({ shader, entry, key, stage: { V: 'vs', P: 'fs', C: 'cs' }[entry[0]], source: `${shader} ${entry} ç` });

test('readPack', () => {
  const modules = [module('pbr', 'T0_SKIN0', 'PSMain'), module('sort', 'default', 'CSCount')];
  const bytes = pack(3, modules);
  assert.deepEqual(readPack(bytes, 3), modules);
  assert.deepEqual(readPack(pack(3, []), 3), []);
  assert.throws(() => readPack(bytes, 4), /target 3, expected 4/);
  assert.throws(() => readPack(bytes.subarray(0, -1), 3), /truncated/);
  assert.throws(() => readPack(Buffer.from('{}'), 3), /not a \.shaderpack/);
});

test('pairs: the vertex shader of the same name, else VSMain; nothing is left out', () => {
  const names = (modules) => pairs(modules).map(({ vs, fs }) => `${fs.shader}/${fs.key} ${vs.entry}+${fs.entry}`);
  assert.deepEqual(names([module('d', 'k', 'PSDepth'), module('d', 'k', 'PSMain'), module('d', 'k', 'VSDepth'), module('d', 'k', 'VSMain')]),
    ['d/k VSDepth+PSDepth', 'd/k VSMain+PSMain']);
  assert.deepEqual(names([module('ggx', 'k', 'PSCharlie'), module('ggx', 'k', 'PSMain'), module('ggx', 'k', 'VSMain')]),
    ['ggx/k VSMain+PSCharlie', 'ggx/k VSMain+PSMain']);
  assert.throws(() => pairs([module('a', 'k1', 'PSMain'), module('a', 'k2', 'VSMain')]), /in no program: a\/k1\/PSMain, a\/k2\/VSMain/);
  assert.throws(() => pairs([module('a', 'k', 'PSMain'), module('a', 'k', 'VSMain'), module('a', 'k', 'VSOther')]), /in no program: a\/k\/VSOther/);
});

test('wgsl: a message or an error scope fails its module; a blind check fails', async () => {
  const error = [{ type: 'error', text: '1:2: bad' }];
  // The page functions are only told apart by their arguments: (none) opens the device, (code) creates a module.
  const browser = (answer) => async (fn, code) => (code === undefined ? undefined : answer(code));
  const modules = [module('a', 'k', 'PSMain'), module('b', 'k', 'PSMain'), module('c', 'k', 'CSMain')];
  const lines = [];
  const errors = await checkModules(browser((code) => (code.startsWith('a') ? [] : code.startsWith('b') ? [{ type: 'warning', text: 'hm' }] : error)),
    modules, (l) => lines.push(l));
  assert.equal(errors, 1);
  assert.deepEqual(lines, ['warning b/k/PSMain hm', 'error c/k/CSMain 1:2: bad', '3 modules, 1 errors']);
  await assert.rejects(checkModules(browser(() => []), modules, () => {}), /no error for a broken module/);
});

test('glsl: errors, times and the slowest ten; a blind check fails', async () => {
  const programs = Array.from({ length: 12 }, (_, i) => ({ vs: module(`s${i}`, 'k', 'VSMain'), fs: module(`s${i}`, 'k', 'PSMain') }));
  const browser = (broken) => async (fn, sources) => {
    if (!sources) return undefined;
    if (sources[0].startsWith('#version')) return { ms: 1, errors: broken };
    const i = Number(/^s(\d+)/.exec(sources[1])[1]);
    return { ms: i, errors: i === 3 ? ['link: no'] : [] };
  };
  const lines = [];
  assert.equal(await checkPrograms(browser(['link: x']), programs, (l) => lines.push(l)), 1);
  assert.ok(lines.includes('error s3/k/VSMain+PSMain link: no'));
  assert.deepEqual(lines.slice(-12, -9), ['link time 66 ms, slowest ten:', '  11 ms s11/k/VSMain+PSMain', '  10 ms s10/k/VSMain+PSMain']);
  assert.equal(lines.at(-1), '12 programs, 1 errors');
  await assert.rejects(checkPrograms(browser([]), programs, () => {}), /no error for a broken program/);
});

test('command line', () => {
  assert.equal(parseArgs(['--pack', 'x']).timeout, 1800);
  assert.throws(() => parseArgs([]), /--pack/);
  assert.throws(() => parseArgs(['--pack', 'x', '--mode', 'chrome']), /unknown mode/);
  assert.throws(() => parseArgs(['--pack', 'x', '--timeout', '0']), /--timeout/);
});
