// apps/web/files.js in Node: which files a model needs. No browser.
import assert from 'node:assert/strict';
import test from 'node:test';
import { collect, normalize, readJson, referencedUris, resolveUri } from '../../apps/web/files.js';

const text = (path, content) => ({ path, blob: new Blob([typeof content === 'string' ? content : JSON.stringify(content)]) });

function glb(json) {
  const body = new TextEncoder().encode(JSON.stringify(json));
  const head = new DataView(new ArrayBuffer(20));
  [0x46546c67, 2, 20 + body.length, body.length, 0x4e4f534a].forEach((v, i) => head.setUint32(4 * i, v, true));
  return new Blob([head, body]);
}

test('paths', () => {
  assert.equal(normalize('a/./b//../c.png'), 'a/c.png');
  assert.equal(normalize('../c.png'), null);
  assert.equal(resolveUri('m/x.gltf', 'tex/a%20b.png'), 'm/tex/a b.png');
  assert.equal(resolveUri('m/x.gltf', '../../a.png'), null);
  assert.equal(resolveUri('x.gltf', '%zz'), null);
});

test('the references of a model', async () => {
  const json = { buffers: [{ uri: 'a.bin' }, { byteLength: 4 }], images: [{ uri: 'data:image/png;base64,AA' }, { uri: 'a.bin' },
    { uri: 'https://example.org/x.png' }, { uri: 't/b.png' }, null] };
  assert.deepEqual(referencedUris(json), ['a.bin', 't/b.png']);
  assert.deepEqual(referencedUris(await readJson('x.glb', glb(json))), ['a.bin', 't/b.png']);
  assert.deepEqual(referencedUris({ buffers: 3 }), []);
  assert.equal(await readJson('x.glb', new Blob(['glTF'])), null);
  assert.equal(await readJson('x.gltf', new Blob(['{'])), null);
});

test('files of one folder, of a tree, and flat', async () => {
  const model = { buffers: [{ uri: 'box.bin' }], images: [{ uri: 'textures/Logo.png' }] };
  const names = async (entries) => { const r = await collect(entries); return [r.model, r.files.map((f) => f.path), r.missing]; };
  assert.deepEqual(await names([text('d/textures/Logo.png', ''), text('d/box.gltf', model), text('d/box.bin', ''), text('d/readme.md', '')]),
    ['d/box.gltf', ['d/box.gltf', 'd/box.bin', 'd/textures/Logo.png'], []]);
  assert.deepEqual(await names([text('logo.PNG', ''), text('box.gltf', model), text('box.bin', '')]),
    ['box.gltf', ['box.gltf', 'box.bin', 'textures/Logo.png'], []]);
  assert.deepEqual(await names([text('box.gltf', model), text('box.bin', '')]), ['box.gltf', ['box.gltf', 'box.bin'], ['textures/Logo.png']]);
  assert.deepEqual(await names([text('readme.md', '')]), [null, [], []]);
  assert.deepEqual((await names([text('d/e/a.glb', ''), text('d/z.gltf', {}), text('d/b.gltf', {})]))[0], 'd/b.gltf');
});
