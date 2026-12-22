// Unit tests for the pure helpers of the reference generator.
// Run: node --test tools/refgen/test/
import { test } from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import zlib from 'node:zlib';
import { parseArgs, encodePngRgb, rgbaBottomUpToRgbTopDown, pixelStats, sha256Hex, differingPixelFraction, timedName, geometryProblem, parseBackground, RENDERERS } from '../lib.mjs';

test('parseArgs reads models list, out, size and defaults', () => {
  const a = parseArgs(['--models', 'DamagedHelmet,MetalRoughSpheres', '--out', 'x/y', '--width', '256']);
  assert.deepEqual(a.models, ['DamagedHelmet', 'MetalRoughSpheres']);
  assert.equal(a.out, 'x/y');
  assert.equal(a.width, 256);
  assert.equal(a.height, 512);
  assert.equal(a.mode, 'auto');
});

test('parseArgs --use-punctual turns KHR_lights_punctual on (default off, plan F3 Task 7)', () => {
  assert.equal(parseArgs(['--models', 'A', '--out', 'o']).usePunctual, false);
  assert.equal(parseArgs(['--models', 'A', '--out', 'o', '--use-punctual']).usePunctual, true);
});

test('parseArgs rejects unknown flags and bad sizes', () => {
  assert.throws(() => parseArgs(['--bogus']), /unknown argument/);
  assert.throws(() => parseArgs(['--width', '0']), /--width/);
  assert.throws(() => parseArgs(['--mode', 'wat']), /--mode/);
});

test('rgbaBottomUpToRgbTopDown flips rows and drops alpha', () => {
  // 1x2 image: bottom row (first in GL order) red, top row green.
  const gl = Uint8Array.from([255, 0, 0, 255, 0, 255, 0, 255]);
  const rgb = rgbaBottomUpToRgbTopDown(gl, 1, 2);
  assert.deepEqual([...rgb], [0, 255, 0, 255, 0, 0]);
});

test('encodePngRgb writes a valid 8-bit RGB PNG that round-trips', () => {
  const w = 2, h = 2;
  const rgb = Uint8Array.from([1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12]);
  const png = encodePngRgb(rgb, w, h);
  assert.deepEqual([...png.subarray(0, 8)], [137, 80, 78, 71, 13, 10, 26, 10]);
  assert.equal(png.readUInt32BE(16), w);
  assert.equal(png.readUInt32BE(20), h);
  assert.equal(png[24], 8); // bit depth
  assert.equal(png[25], 2); // colour type RGB
  // Locate IDAT and inflate it back.
  let off = 8, idat = [];
  while (off < png.length) {
    const len = png.readUInt32BE(off);
    const type = png.toString('latin1', off + 4, off + 8);
    if (type === 'IDAT') idat.push(png.subarray(off + 8, off + 8 + len));
    off += 12 + len;
  }
  const raw = zlib.inflateSync(Buffer.concat(idat));
  assert.deepEqual([...raw], [0, 1, 2, 3, 4, 5, 6, 0, 7, 8, 9, 10, 11, 12]);
});

test('pixelStats: flat image has zero std-dev, varied image does not', () => {
  const flat = new Uint8Array(3 * 16).fill(58);
  assert.equal(pixelStats(flat).stdDev, 0);
  const varied = Uint8Array.from({ length: 48 }, (_, i) => (i * 37) % 256);
  assert.ok(pixelStats(varied).stdDev > 10);
});

test('sha256Hex matches known digest', () => {
  assert.equal(sha256Hex(Buffer.from('abc')),
    'ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad');
});

test('differingPixelFraction counts RGBA pixels whose max channel delta exceeds the threshold', () => {
  // 4 pixels; alpha is ignored.
  const bg = Uint8Array.from([10, 10, 10, 255, 10, 10, 10, 255, 10, 10, 10, 255, 10, 10, 10, 255]);
  assert.equal(differingPixelFraction(bg, bg, 8), 0);
  const model = Uint8Array.from([10, 10, 10, 0, 18, 10, 10, 255, 10, 19, 10, 255, 200, 0, 90, 255]);
  // pixel 0: alpha only -> same; pixel 1: delta 8 (not > 8) -> same; pixels 2, 3 differ.
  assert.equal(differingPixelFraction(model, bg, 8), 0.5);
  assert.throws(() => differingPixelFraction(model, bg.subarray(0, 8), 8), /size/);
});

// --- plan F4 Task 6: timestamped references (--times) ------------------------------------------------------------------

test('parseArgs --times: per-model times, kept as written, default none (t = 0 behaviour)', () => {
  assert.equal(parseArgs(['--models', 'A', '--out', 'o']).times, null);
  const a = parseArgs(['--models', 'BoxAnimated,Fox', '--out', 'o', '--times', 'BoxAnimated=1.113,2.596;Fox=0.5']);
  assert.deepEqual([...a.times.keys()], ['BoxAnimated', 'Fox']);
  assert.deepEqual(a.times.get('BoxAnimated').map((t) => t.text), ['1.113', '2.596']);
  assert.deepEqual(a.times.get('BoxAnimated').map((t) => t.value), [1.113, 2.596]);
  assert.deepEqual(a.times.get('Fox').map((t) => t.text), ['0.5']);
});

test('parseArgs --times rejects 0, negatives, NaN, Inf, empty and malformed entries', () => {
  const run = (t) => parseArgs(['--models', 'A', '--out', 'o', '--times', t]);
  assert.throws(() => run('A=0'), /--times.*> 0/);
  assert.throws(() => run('A=0.0'), /--times.*> 0/);
  assert.throws(() => run('A=-1'), /--times.*> 0/);
  assert.throws(() => run('A=NaN'), /--times/);
  assert.throws(() => run('A=Infinity'), /--times/);
  assert.throws(() => run('A=1e999'), /--times/);
  assert.throws(() => run('A='), /--times/);
  assert.throws(() => run('A=1,,2'), /--times/);
  assert.throws(() => run('A=0x10'), /--times/);
  assert.throws(() => run('=1'), /--times/);
  assert.throws(() => run('A'), /--times/);
  assert.throws(() => run('A=1;A=2'), /--times.*twice/);
  assert.throws(() => run('A=1,1'), /--times.*twice/);
});

test('parseArgs --times: every timed model must be in --models', () => {
  assert.throws(() => parseArgs(['--models', 'A', '--out', 'o', '--times', 'B=1']), /--times.*B.*--models/);
});

test('timedName: <Model>@<t>.png with t printed as given', () => {
  assert.equal(timedName('BoxAnimated', '1.113'), 'BoxAnimated@1.113');
  assert.equal(timedName('Fox', '0.5'), 'Fox@0.5');
  assert.equal(timedName('Fox', '2.000'), 'Fox@2.000');
});

// --- plan F6 Task 1: KHR_materials_variants references (--variants) ---------------------------------------------------

test('parseArgs --variants: per-model variant names, kept as written (inner spaces), default none', async () => {
  const { variantName } = await import('../lib.mjs');
  assert.equal(parseArgs(['--models', 'A', '--out', 'o']).variants, null);
  const a = parseArgs(['--models', 'MaterialsVariantsShoe,CarConcept', '--out', 'o',
    '--variants', 'MaterialsVariantsShoe=midnight,beach,street;CarConcept=Carmine Candy, Pearly Swirly']);
  assert.deepEqual([...a.variants.keys()], ['MaterialsVariantsShoe', 'CarConcept']);
  assert.deepEqual(a.variants.get('MaterialsVariantsShoe'), ['midnight', 'beach', 'street']);
  assert.deepEqual(a.variants.get('CarConcept'), ['Carmine Candy', 'Pearly Swirly']);
  assert.equal(variantName('CarConcept', 'Carmine Candy'), 'CarConcept@variant=Carmine Candy');
});

test('parseArgs --variants rejects empty, duplicate, malformed and file-name-unsafe entries', () => {
  const run = (v) => parseArgs(['--models', 'A,B', '--out', 'o', '--variants', v]);
  assert.throws(() => run('A='), /--variants/);
  assert.throws(() => run('A=x,,y'), /--variants/);
  assert.throws(() => run('=x'), /--variants/);
  assert.throws(() => run('A'), /--variants/);
  assert.throws(() => run('A=x;A=y'), /--variants.*twice/);
  assert.throws(() => run('A=x,x'), /--variants.*twice/);
  assert.throws(() => run('A=a/b'), /--variants.*file name/);
  assert.throws(() => run('A=a:b'), /--variants.*file name/);
  assert.throws(() => run('A=default'), /--variants.*default/);
  assert.throws(() => parseArgs(['--models', 'A', '--out', 'o', '--variants', 'B=x']), /--variants.*B.*--models/);
  assert.equal(run('A=x;B=y').variants.size, 2);
});

test('parseArgs --variants and --times are exclusive per model', () => {
  assert.throws(() => parseArgs(['--models', 'A', '--out', 'o', '--times', 'A=1', '--variants', 'A=x']), /--variants.*--times/);
});

test('geometryProblem: faces, or splats without faces (plan F6b Task 3)', () => {
  assert.equal(geometryProblem({ meshCount: 1, faceCount: 12 }), null);
  assert.equal(geometryProblem({ meshCount: 1, faceCount: 0, splatPrimitives: 1 }), null);
  assert.match(geometryProblem({ meshCount: 1, faceCount: 0 }), /no geometry rendered/);
  assert.match(geometryProblem({ meshCount: 1, faceCount: 0, splatPrimitives: 0 }), /no geometry rendered/);
  assert.match(geometryProblem({ meshCount: 0, faceCount: 0, splatPrimitives: 1 }), /no geometry rendered/);
  assert.match(geometryProblem(undefined), /no geometry rendered/);
});

test('--renderer: 1.1.0 by default, 1.2.0 on request, both pinned in the lock file (plan F6b Task 3)', () => {
  assert.equal(parseArgs(['--models', 'A', '--out', 'o']).renderer, '1.1.0');
  assert.equal(parseArgs(['--models', 'A', '--out', 'o', '--renderer', '1.2.0']).renderer, '1.2.0');
  assert.throws(() => parseArgs(['--renderer', '1.3.0']), /--renderer must be one of 1\.1\.0, 1\.2\.0/);
  assert.throws(() => parseArgs(['--renderer', 'toString']), /--renderer must be one of/);
  const lock = JSON.parse(fs.readFileSync(new URL('../package-lock.json', import.meta.url), 'utf8'));
  for (const [version, r] of Object.entries(RENDERERS)) assert.equal(lock.packages[r.lockKey].version, version);
});

test('--background: three display values in 0..1 (plan F6b Task 3)', () => {
  assert.equal(parseArgs(['--models', 'A', '--out', 'o']).background, null);
  assert.deepEqual(parseArgs(['--background', '0.25,0.5,0.75']).background, [0.25, 0.5, 0.75]);
  for (const bad of ['1,2', '0,0,1.5', '0,,0', 'a,b,c', '0,0,0,1']) assert.throws(() => parseBackground(bad), /--background/);
});
