// The page of the browser viewer (plan F10 Task 16): chooses the backend, loads the program (main.cpp) and the files, runs the
// frame loop, and shows progress and messages.
//
// Address: ?backend=auto|webgpu|webgl2   auto: WebGPU when the browser has a device for it, else WebGL2
//          &model=<URL of this site>     a .glb, or a .gltf whose files lie beside it
//          &cvar=<name>=<value>          a setting, any number of them
//
// The program is suspended while a call of it waits for the browser (JSPI), and then no other call may enter it. So every call
// is made in turn(), one after the other: the page only queues what it wants ("jobs") and reads the last status.
import { baseName, collect, isModel, referencedUris, readJson, resolveUri } from './files.js';

const $ = (id) => document.getElementById(id);
const params = new URLSearchParams(location.search);
const PROGRAMS = {
  webgpu: { title: 'WebGPU', pack: 'wgsl.shaderpack' },
  webgl2: { title: 'WebGL2', pack: 'glsl-es300.shaderpack' },
};
const DATA = [ // [on the server, in the memory file system]
  ['config/DefaultEngine.ini', '/app/Config/DefaultEngine.ini'],
  ['config/DefaultScalability.ini', '/app/Config/DefaultScalability.ini'],
  ['environments/Cannon_Exterior.hdr', '/app/assets/environments/Cannon_Exterior.hdr'],
];
const GROUPS = ['Shadow', 'Lighting', 'PostProcess', 'Texture', 'Effects', 'AntiAliasing', 'Resolution']; // scalability
const STAGES = ['Decoding images', 'Reading geometry', 'Uploading textures', 'Filtering the environment', 'Linking shader programs'];
const ADAPTER_SECONDS = 20; // for the answer to requestAdapter(): up to 12.5 s were measured on a machine under full load
const USER_INI = '/user/Engine.ini', STORE = 'engine-viewer.ini';

const state = {
  backend: null, module: null, running: false, status: {},
  shown: null, // { model, files } of the model in the canvas, for a new start after a lost device
  opening: null, // the one that is being loaded
  directory: 0, // of the memory file system, one per model
  restarts: 0, restarted: null, // the text of the loss that a new start followed
  error: null, // the error that the page found itself
  progress: null, stages: [], // what the bar shows; every stage since the last open, for the tests
  longestFrameMs: 0, longestGapMs: 0, // since the last open: one turn of the program, and the page without an answer
};
const jobs = [];

// --- messages -------------------------------------------------------------------------------------------------------------

function say(text, action = null) {
  $('message-text').textContent = text;
  $('message').hidden = false;
  const button = $('message-action');
  button.hidden = !action;
  button.textContent = action?.label ?? '';
  button.onclick = action && (() => { hideMessage(); action.run(); });
}
function hideMessage() {
  const inside = $('message').contains(document.activeElement);
  $('message').hidden = true;
  if (inside) $('canvas').focus();
}
$('message-close').onclick = hideMessage;

// What the user hears about a problem; the scene that is there stays.
function complain(text) {
  state.error = text;
  say(text);
}

function progress(text, done = null, total = null) {
  if (text === null) {
    state.progress = null;
    $('loading').hidden = true;
    return;
  }
  const label = text.replace(/ [\d.]+ .*$/, '');
  if (state.stages.at(-1) !== label) state.stages.push(label);
  state.progress = { text, done, total };
  $('loading').hidden = false;
  $('empty').hidden = true;
  $('loading-text').textContent = text;
  const bar = $('loading-bar');
  if (total) {
    bar.max = total;
    bar.value = done;
  } else {
    bar.removeAttribute('value');
  }
}

// --- downloads ------------------------------------------------------------------------------------------------------------

const megabytes = (n) => (n / 1e6).toFixed(1);

// A file of the server as a Blob, with its progress. `sameOrigin`: also after a redirect.
async function download(url, name, sameOrigin = false) {
  const response = await fetch(url, sameOrigin ? { mode: 'same-origin' } : {});
  if (!response.ok) throw new Error(`${name}: the server answered ${response.status}`);
  const total = response.headers.get('Content-Encoding') ? 0 : Number(response.headers.get('Content-Length') ?? 0);
  const parts = [];
  let done = 0;
  for (const reader = response.body.getReader(); ;) {
    const { value, done: end } = await reader.read();
    if (end) break;
    parts.push(value);
    done += value.length;
    progress(`Downloading ${name} ${megabytes(done)}${total ? ` of ${megabytes(total)}` : ''} MB`, done, total);
  }
  return new Blob(parts, { type: response.headers.get('Content-Type') ?? '' });
}

// ?model=: the model, and the files that its JSON names.
async function downloadModel(address) {
  const url = new URL(address, location.href);
  const path = decodeURIComponent(url.pathname).slice(1);
  if (url.origin !== location.origin) throw new Error(`${address}: a model must come from this site`);
  if (!isModel(path)) throw new Error(`${address}: not a .glb or .gltf file`);
  const files = [{ path, blob: await download(url, baseName(path), true) }];
  for (const uri of referencedUris(await readJson(path, files[0].blob))) {
    const file = resolveUri(path, uri);
    if (file !== null) files.push({ path: file, blob: await download(new URL(uri, url), baseName(file), true) });
  }
  return { model: path, files };
}

// --- the program ------------------------------------------------------------------------------------------------------------

async function hasWebGpu() {
  if (!navigator.gpu) return 'this browser has no WebGPU, or it is switched off';
  let timer;
  const late = new Promise((_, reject) => {
    timer = setTimeout(() => reject(new Error(`the browser has not answered within ${ADAPTER_SECONDS} s`)), ADAPTER_SECONDS * 1000);
  });
  try {
    const adapter = await Promise.race([navigator.gpu.requestAdapter({ powerPreference: 'high-performance' }), late]);
    return adapter ? null : 'the browser has no graphics device for it';
  } catch (e) {
    return e.message;
  } finally {
    clearTimeout(timer);
  }
}
const hasWebGl2 = () => {
  const gl = document.createElement('canvas').getContext('webgl2');
  gl?.getExtension('WEBGL_lose_context')?.loseContext();
  return gl ? null : 'this browser has no WebGL2, or it is switched off';
};
const isBuilt = async (backend) => (await fetch(`${backend}/viewer.js`, { method: 'HEAD' })).ok;

function other(backend) {
  const next = backend === 'webgpu' ? 'webgl2' : 'webgpu';
  return { label: `Use ${PROGRAMS[next].title}`, run: () => { params.set('backend', next); location.search = params; } };
}

// The backend to start, or null after a message.
async function chooseBackend() {
  const wanted = params.get('backend') ?? 'auto';
  const reasons = [];
  for (const backend of wanted === 'auto' ? ['webgpu', 'webgl2'] : [wanted]) {
    if (!Object.hasOwn(PROGRAMS, backend)) {
      complain(`Unknown backend "${backend}": use webgpu, webgl2 or auto.`);
      return null;
    }
    const reason = (backend === 'webgpu' ? await hasWebGpu() : hasWebGl2()) ?? (await isBuilt(backend) ? null : 'this site was built without it');
    if (!reason) return backend;
    reasons.push(`${PROGRAMS[backend].title} is not available: ${reason}.`);
  }
  state.error = reasons.join(' ');
  say(state.error, wanted === 'auto' ? null : other(wanted));
  return null;
}

// Not a promise of the program: only between two turns.
function command(name, value = 0) {
  jobs.push(() => state.module.ccall('webCommand', 'number', ['string', 'number'], [name, value]));
}

async function loadProgram(backend) {
  const { title, pack } = PROGRAMS[backend];
  const wasm = await (await download(`${backend}/viewer.wasm`, `the ${title} program`)).arrayBuffer();
  const files = [[await download(`${backend}/${pack}`, 'the shaders'), `/app/shaders/${pack}`]];
  for (const [from, to] of DATA) files.push([await download(from, baseName(from)), to]);
  progress('Starting');
  const { default: create } = await import(`./${backend}/viewer.js`);
  const module = await create({ wasmBinary: wasm, onProgress: onProgramProgress });
  for (const [blob, to] of files) await writeFile(module, to, blob);
  module.FS.mkdirTree('/user');
  const level = backend === 'webgpu' ? 1 : 0; // the first visit on a phone starts at Medium, without compute shaders at Low
  const first = stored() === null && matchMedia('(pointer: coarse)').matches ? GROUPS.map((g) => `sg.${g}Quality=${level}`) : [];
  const settings = params.getAll('cvar').filter((c) => /^[\w.]+=[^\r\n]*$/.test(c));
  module.FS.writeFile(USER_INI, `${stored() ?? '[SystemSettings]\n'}\n[SystemSettings]\n${[...first, ...settings].join('\n')}\n`);
  return module;
}

function onProgramProgress(stage, done, total) {
  const text = STAGES[stage] ?? 'Loading';
  progress(total === 100 ? `${text} ${done} %` : `${text} ${Math.min(done + 1, total)} of ${total}`, done, total);
}

// "Save" of the section Scalability writes the file; it comes back at the next visit.
function stored() {
  try { return localStorage.getItem(STORE); } catch { return null; }
}
let savedAt = null;
function storeSettings() {
  const time = state.module.FS.stat(USER_INI).mtime.getTime();
  if (savedAt !== null && savedAt !== time) {
    try { localStorage.setItem(STORE, state.module.FS.readFile(USER_INI, { encoding: 'utf8' })); } catch { /* no storage: only this visit */ }
  }
  savedAt = time;
}

async function writeFile(module, path, blob) {
  module.FS.mkdirTree(path.slice(0, path.lastIndexOf('/')));
  module.FS.writeFile(path, new Uint8Array(await blob.arrayBuffer()), { canOwn: true });
}
function removeTree(module, path) {
  if (!module.FS.analyzePath(path).exists) return;
  for (const name of module.FS.readdir(path)) {
    if (name === '.' || name === '..') continue;
    const file = `${path}/${name}`;
    if (module.FS.isDir(module.FS.stat(file).mode)) removeTree(module, file);
    else module.FS.unlink(file);
  }
  module.FS.rmdir(path);
}

const call = (name, types, values) => state.module.ccall(name, 'number', types, values, { async: true });

function readStatus() {
  state.status = JSON.parse(state.module.ccall('webStatusJson', 'string', [], []));
}

// After a lost device: a context belongs to its canvas for life. unconfigure(): Firefox draws nothing of the page any more while
// it waits for the last frame of the old one.
function replaceCanvas() {
  if (state.backend === 'webgpu') $('canvas').getContext('webgpu')?.unconfigure();
  const old = $('canvas'), canvas = old.cloneNode(false);
  const focused = document.activeElement === old;
  old.replaceWith(canvas);
  if (focused) canvas.focus();
}

async function init() {
  const code = await call('webInit', ['string', 'string'], ['#canvas', state.backend]);
  readStatus();
  if (code) throw new Error(state.status.error);
  layout();
  if (panelOpen === null) panelOpen = !docked() && matchMedia('(min-width: 1200px)').matches;
  command('panel', panelOpen ? 1 : 0);
}

async function open({ model, files }) {
  const { module } = state;
  const root = `/model/${++state.directory}`;
  if (state.opening) removeTree(module, state.opening.root);
  state.opening = { model, files, root, name: baseName(model) };
  state.error = null;
  state.longestFrameMs = state.longestGapMs = 0;
  progress(`Reading ${baseName(model)}`);
  for (const f of files) await writeFile(module, `${root}/${f.path}`, f.blob);
  await call('webOpen', ['string'], [`${root}/${model}`]);
}

// The device is gone, or the program has failed. One new start by itself, the next ones by the user.
async function lost(reason) {
  reason = reason.replace(/^(webgpu|gles): (device lost: )?/, '');
  replaceCanvas();
  if (state.restarts > 0) {
    state.running = false;
    progress(null);
    state.error = `The graphics device was lost again (${reason}).`;
    say(state.error, { label: 'Restart', run: () => { state.running = true; jobs.push(() => restart(reason)); } });
    return;
  }
  await restart(reason);
}
async function restart(reason) {
  ++state.restarts;
  state.restarted = reason;
  state.error = null;
  say(`The graphics device was lost (${reason}). The viewer starts again.`);
  const again = state.opening ?? state.shown;
  state.status = {};
  progress('Starting');
  await init();
  if (again) await open(again);
  else progress(null);
}

// --- the loop ---------------------------------------------------------------------------------------------------------------

let busy = false, turns = 0, before = 0;

// Firefox gives no more animation frames when the device is lost while a frame of it is on its way to the screen, so a timer
// asks for the frame that finds the loss.
let watchdog = 0;
function tick(now) {
  clearTimeout(watchdog);
  const id = requestAnimationFrame(tick);
  watchdog = setTimeout(() => { cancelAnimationFrame(id); tick(performance.now()); }, 1000);
  if (state.opening && before) state.longestGapMs = Math.max(state.longestGapMs, now - before);
  before = now;
  if (busy || !state.running || document.hidden) return;
  busy = true;
  turn(now).catch(fatal).finally(() => { busy = false; ++turns; });
}
document.addEventListener('visibilitychange', () => { before = 0; });

async function turn(now) {
  while (jobs.length) await jobs.shift()();
  if (!state.running) return;
  const start = performance.now();
  const code = await call('webFrame', ['number'], [now]);
  if (state.opening) state.longestFrameMs = Math.max(state.longestFrameMs, performance.now() - start);
  readStatus();
  if (code) {
    await lost(state.status.error ?? `error ${code}`);
    return;
  }
  if (state.opening && !state.status.loading) opened();
  storeSettings();
  refresh();
}

// The load has ended, well or not.
function opened() {
  const { model, files, root, name } = state.opening;
  state.opening = null;
  removeTree(state.module, root);
  progress(null);
  if (state.status.error) {
    complain(state.status.error);
    return;
  }
  state.shown = { model, files };
  document.title = `${name} - glTF viewer`;
  $('canvas').setAttribute('aria-label', `3D view of ${name}`);
  if (!state.restarted) hideMessage();
  state.restarted = null;
}

// An exception: the program cannot go on.
function fatal(e) {
  state.running = false;
  progress(null);
  const text = e instanceof WebAssembly.Exception ? state.module.getExceptionMessage(e).join(': ') : e.message;
  state.error = `The viewer has stopped: ${text}`;
  console.error(e);
  say(state.error, { label: 'Reload the page', run: () => location.reload() });
}

function refresh() {
  const { status } = state;
  const animated = Boolean(status.animations);
  const show = (id, disabled, pressed) => {
    if ($(id).disabled !== disabled) $(id).disabled = disabled;
    if (pressed !== undefined && $(id).getAttribute('aria-pressed') !== String(pressed)) $(id).setAttribute('aria-pressed', pressed);
  };
  show('fit', !status.model);
  show('play', !animated);
  const label = animated && status.playing ? 'Pause' : 'Play';
  if ($('play').textContent !== label) $('play').textContent = label;
  show('panel', !state.running, Boolean(status.panel?.open));
  $('empty').hidden = Boolean(status.model || state.opening || state.progress);
}

// --- what the user does -------------------------------------------------------------------------------------------------------

let panelOpen = null;
const docked = () => !matchMedia('(min-width: 1000px) and (min-height: 620px) and (max-resolution: 1.25dppx) and (pointer: fine)').matches;
const layout = () => command('docked', docked() ? 1 : 0); // the windows of the desktop need their place
addEventListener('resize', () => { if (state.module) layout(); });

let touch = false; // tells the program whether the events of the canvas come from fingers
$('stage').addEventListener('pointerdown', (e) => {
  if (!state.module || touch === (e.pointerType !== 'mouse')) return;
  touch = !touch;
  command('touch', touch ? 1 : 0);
}, true);

const togglePanel = (byKey) => {
  const open = !state.status.panel?.open;
  command('panel', open ? (byKey ? 2 : 1) : 0);
  if (open && byKey) $('canvas').focus();
};
// The program is busy for seconds while it loads: the last wish counts, and it is served after that.
$('fit').onclick = () => command('fit');
$('play').onclick = () => command('play', state.status.playing ? 0 : 1);
$('panel').onclick = (e) => togglePanel(e.detail === 0); // 0: Enter or Space
$('help').onclick = () => $('controls').showModal();
$('open').onclick = $('choose').onclick = () => $('files').click();
$('folder').onclick = () => $('directory').click();
if (!('webkitdirectory' in $('directory')) || matchMedia('(pointer: coarse)').matches) $('folder').hidden = true; // phones have no folders

addEventListener('keydown', (e) => {
  if (e.ctrlKey || e.altKey || e.metaKey || $('controls').open || e.target instanceof HTMLInputElement) return;
  const inPanel = document.activeElement === $('canvas') && state.status.panel?.typing;
  const action = { o: () => $('files').click(), p: () => togglePanel(true), h: () => $('controls').showModal() }[e.key.toLowerCase()];
  if (!action || inPanel) return;
  e.preventDefault();
  action();
});

// Entries: [{ path, blob }].
async function openEntries(entries) {
  const { model, files, missing } = await collect(entries);
  if (!model) return complain(`${entries.map((e) => baseName(e.path)).slice(0, 3).join(', ') || 'Nothing'}: not a .glb or .gltf file.`);
  if (missing.length) {
    return complain(`${baseName(model)}: ${missing.slice(0, 5).join(', ')}${missing.length > 5 ? ' and more' : ''} not found. ` +
      'Choose the model together with all of its files, or drop the folder.');
  }
  if (!state.module) return complain('The viewer has not started.');
  jobs.push(() => open({ model, files }));
}
const fromInput = (input) => {
  const entries = [...input.files].map((f) => ({ path: f.webkitRelativePath || f.name, blob: f }));
  input.value = ''; // the same files can be chosen again
  if (entries.length) openEntries(entries);
};
$('files').onchange = (e) => fromInput(e.target);
$('directory').onchange = (e) => fromInput(e.target);

// Every file below a dropped folder.
async function* filesBelow(entry) {
  if (entry.isFile) {
    yield { path: entry.fullPath.replace(/^\//, ''), blob: await new Promise((resolve, reject) => { entry.file(resolve, reject); }) };
    return;
  }
  const reader = entry.createReader();
  for (;;) {
    const batch = await new Promise((resolve, reject) => { reader.readEntries(resolve, reject); });
    if (!batch.length) return;
    for (const child of batch) yield* filesBelow(child);
  }
}
let over = 0; // dragenter and dragleave come for every element
const hasFiles = (e) => e.dataTransfer?.types.includes('Files');
const highlight = (n) => { over = Math.max(0, n); $('drop').hidden = over === 0; };
addEventListener('dragenter', (e) => { if (hasFiles(e)) highlight(over + 1); });
addEventListener('dragleave', (e) => { if (hasFiles(e)) highlight(over - 1); });
addEventListener('dragover', (e) => { if (hasFiles(e)) e.preventDefault(); });
addEventListener('drop', async (e) => {
  if (!hasFiles(e)) return;
  e.preventDefault();
  highlight(0);
  const items = [...e.dataTransfer.items].filter((i) => i.kind === 'file').map((i) => i.webkitGetAsEntry?.() ?? i.getAsFile());
  const entries = [];
  try {
    for (const item of items) {
      if (item instanceof File) entries.push({ path: item.name, blob: item });
      else if (item) for await (const f of filesBelow(item)) entries.push(f);
    }
    await openEntries(entries);
  } catch (error) {
    complain(`The files cannot be read: ${error.message}`);
  }
});

// --- start --------------------------------------------------------------------------------------------------------------------

async function start() {
  progress('Starting');
  if (typeof WebAssembly.Suspending !== 'function') {
    throw new Error('this browser is too old: it has no JavaScript Promise Integration for WebAssembly');
  }
  const backend = await chooseBackend();
  if (!backend) {
    progress(null);
    return;
  }
  state.backend = backend;
  state.module = await loadProgram(backend);
  progress('Starting');
  await init();
  progress(null);
  state.running = true;
  refresh();
  requestAnimationFrame(tick);
  if (params.has('model')) {
    try {
      const model = await downloadModel(params.get('model'));
      jobs.push(() => open(model));
    } catch (e) {
      progress(null);
      complain(e.message);
    }
  }
}

// For the console and the tests: a copy of what the page and the program know. It does not enter the program.
globalThis.viewer = {
  status: () => ({ ...state.status, error: state.error ?? state.status.error ?? null, backend: state.backend, running: state.running,
    loading: state.opening?.name ?? state.progress?.text ?? null, progress: state.progress, stages: state.stages, restarts: state.restarts,
    longestFrameMs: state.longestFrameMs, longestGapMs: state.longestGapMs, queued: jobs.length, busy, turns }),
};

start().catch(fatal);
