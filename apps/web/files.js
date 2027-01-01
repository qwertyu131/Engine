// Which files a glTF model needs, and where they are among those that the user chose (plan F10 Task 16). No DOM: tested in Node.
// An entry is { path, blob }: the path within the dropped or chosen folder, or the plain name of a single file.

export const isModel = (path) => /\.(gltf|glb)$/i.test(path);
export const baseName = (path) => path.slice(path.lastIndexOf('/') + 1);
const directory = (path) => path.slice(0, path.lastIndexOf('/') + 1);

// "a/b/../c" -> "a/c"; null when it leads above the first directory.
export function normalize(path) {
  const parts = [];
  for (const part of path.split('/')) {
    if (part === '' || part === '.') continue;
    if (part !== '..') parts.push(part);
    else if (parts.pop() === undefined) return null;
  }
  return parts.join('/');
}

// The JSON of a .gltf or .glb file as an object, or null: then the engine reports what is wrong with the file.
export async function readJson(path, blob) {
  try {
    if (/\.gltf$/i.test(path)) return JSON.parse(await blob.text());
    const head = new DataView(await blob.slice(0, 20).arrayBuffer());
    if (head.getUint32(0, true) !== 0x46546c67 || head.getUint32(16, true) !== 0x4e4f534a) return null; // "glTF", "JSON"
    return JSON.parse(await blob.slice(20, 20 + head.getUint32(12, true)).text());
  } catch {
    return null;
  }
}

// The files that the JSON names, without data: URIs and without other schemes, which the engine refuses.
export function referencedUris(json) {
  const list = (value) => (Array.isArray(value) ? value : []);
  const uris = [...list(json?.buffers), ...list(json?.images)].map((o) => o?.uri).filter((u) => typeof u === 'string');
  return [...new Set(uris)].filter((u) => !/^[a-z][a-z0-9+.-]*:/i.test(u));
}

// The path of a reference of the model, or null.
export function resolveUri(model, uri) {
  try {
    return normalize(directory(model) + decodeURIComponent(uri));
  } catch {
    return null; // a wrong % sequence
  }
}

// The model among the entries (the one nearest to the top, then by name) and the files that it needs, each under the path that
// the model names. A file that is not there is looked for by its name alone: a user drops the files of several folders
// together. { model, files: [entry], missing: [uri] }; model is null when there is none.
export async function collect(entries) {
  const depth = (p) => p.split('/').length;
  const model = entries.filter((e) => isModel(e.path))
    .sort((a, b) => depth(a.path) - depth(b.path) || (a.path < b.path ? -1 : 1))[0];
  if (!model) return { model: null, files: [], missing: [] };
  const files = [model], missing = [];
  for (const uri of referencedUris(await readJson(model.path, model.blob))) {
    const path = resolveUri(model.path, uri);
    const same = (a, b) => a.toLowerCase() === b.toLowerCase();
    const found = path === null ? undefined : entries.find((e) => e.path === path) ?? entries.find((e) => same(e.path, path)) ??
      entries.find((e) => same(baseName(e.path), baseName(path)));
    if (found) files.push({ path, blob: found.blob });
    else missing.push(uri);
  }
  return { model: model.path, files, missing };
}
