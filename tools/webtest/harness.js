// The page side of run.mjs (plan F10 Task 12a): loads one Emscripten program and runs its main() once.

let entered = false;

// callMain under JSPI: the promise of the exit code. The module may be suspended inside it, and a second entry would run on
// top of the suspended stack, so there is none, also not after the end.
export async function enter(module, args) {
  if (entered) throw new Error('a page enters its module once');
  entered = true;
  return module.callMain(args);
}

// What the browser runs on. WebGPU is asked for only when it is used: without a hardware adapter Firefox ends itself.
export async function identity(backend) {
  const id = { isFallbackAdapter: null, renderer: null, limits: {} };
  if (backend === 'webgpu') { // before the WebGL2 context: after it Firefox 162 needs about 5 s for the answer, else 0.4 s
    const adapter = await navigator.gpu?.requestAdapter();
    if (adapter) {
      id.isFallbackAdapter = adapter.info.isFallbackAdapter ?? null;
      for (const name in adapter.limits) if (typeof adapter.limits[name] === 'number') id.limits[name] = adapter.limits[name];
    }
  }
  const gl = document.createElement('canvas').getContext('webgl2');
  if (gl) {
    const debug = gl.getExtension('WEBGL_debug_renderer_info');
    id.renderer = gl.getParameter(debug ? debug.UNMASKED_RENDERER_WEBGL : gl.RENDERER);
    if (backend === 'webgl2') {
      for (const name in gl) if (/^MAX_[A-Z0-9_]+$/.test(name)) id.limits[name] = gl.getParameter(gl[name]);
    }
    gl.getExtension('WEBGL_lose_context')?.loseContext();
  }
  return id;
}

function describe(e, module) {
  if (e instanceof WebAssembly.Exception && module?.getExceptionMessage) {
    return `uncaught C++ exception: ${module.getExceptionMessage(e).filter(Boolean).join(': ')}\n${e.stack ?? ''}`;
  }
  return e instanceof Error ? `${e.name}: ${e.message}\n${e.stack}` : String(e);
}

function* filesBelow(FS, dir) {
  for (const name of FS.readdir(dir)) {
    if (name === '.' || name === '..') continue;
    const file = `${dir}/${name}`;
    if (FS.isDir(FS.stat(file).mode)) yield* filesBelow(FS, file);
    else yield file;
  }
}

// base: where run.mjs answers. assets: [paths in the memory file system]. out: the directory whose files go back, or null.
// outFiles: files that go back when they are there, under their index.
export async function run({ base, module: name, args, assets, out, outFiles }) {
  const posts = [], errors = [];
  const post = async (path, body) => {
    const r = await fetch(`${base}/${path}`, { method: 'POST', body });
    if (!r.ok) throw new Error(`${path}: ${r.status}`);
  };
  // One request per line, sent at once: the text is out even when the program never returns to the browser.
  const text = (err) => (s) => { posts.push(post('text', JSON.stringify({ seq: posts.length, err, text: s }))); };
  let module, code = null;
  const failed = (e) => errors.push(describe(e, module));
  addEventListener('error', (e) => failed(e.error ?? e.message));
  addEventListener('unhandledrejection', (e) => failed(e.reason));
  try {
    const { default: create } = await import(`${base}/module/${encodeURIComponent(name)}`);
    module = await create({ canvas: document.getElementById('canvas'), print: text(false), printErr: text(true), stdin: () => null });
    const { FS } = module;
    for (const [i, file] of assets.entries()) {
      const r = await fetch(`${base}/asset/${i}`);
      if (!r.ok) throw new Error(`asset ${file}: ${r.status}`);
      FS.mkdirTree(file.slice(0, file.lastIndexOf('/')));
      FS.writeFile(file, new Uint8Array(await r.arrayBuffer()), { canOwn: true });
    }
    if (out) FS.mkdirTree(out);
    code = await enter(module, args);
  } catch (e) {
    failed(e);
  }
  await new Promise((resolve) => { setTimeout(resolve); }); // a rejection of the last callback is reported in its own task
  try {
    if (out && module) {
      for (const file of filesBelow(module.FS, out)) await post(`out/${encodeURIComponent(file.slice(out.length + 1))}`, module.FS.readFile(file));
    }
    for (const [i, file] of outFiles.entries()) {
      if (module?.FS.analyzePath(file).exists) await post(`out/${i}`, module.FS.readFile(file));
    }
    await Promise.all(posts);
  } catch (e) {
    failed(e);
  }
  await post('result', JSON.stringify({ code: code ?? null, errors }));
}
