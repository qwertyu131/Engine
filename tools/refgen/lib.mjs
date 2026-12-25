// Pure helpers for the glTF-Sample-Viewer reference generator (no browser, no network).
import zlib from 'node:zlib';
import crypto from 'node:crypto';

export const MODES = ['auto', 'firefox-headless', 'firefox-headed-offscreen'];

// Plan F6b Task 3: the pinned Sample-Renderer versions (package.json); 1.2.0 is the first that renders
// KHR_gaussian_splatting. 1.1.0 stays the default: every committed reference but sample-viewer-f06b is from it.
export const RENDERERS = {
  '1.1.0': { dir: '@khronosgroup/gltf-viewer', lockKey: 'node_modules/@khronosgroup/gltf-viewer', sourceTag: 'KhronosGroup/glTF-Sample-Renderer v1.1.0 (d59d1d612ab6a6c242ff561b753fd4623a0ee4bd)' },
  '1.2.0': { dir: 'gltf-viewer-1.2.0', lockKey: 'node_modules/gltf-viewer-1.2.0', sourceTag: 'KhronosGroup/glTF-Sample-Renderer v1.2.0' },
};

const USAGE = `usage: node tools/refgen/render.mjs --models <A,B,...|all> --out <dir>
       [--width 512] [--height 512] [--mode auto|firefox-headless|firefox-headed-offscreen]
       [--firefox <firefox.exe>] [--settings <settings.json>] [--use-punctual]
       [--renderer 1.1.0|1.2.0] [--background r,g,b]
       [--times "<Model>=t1,t2;<Model>=t1"] [--variants "<Model>=<name>,<name>;<Model>=<name>"]`;

// --times (plan F4 Task 6): a decimal number > 0 (digits, optional fraction, optional exponent); no hex, NaN or
// Infinity. Kept as written (file name <Model>@<t>.png) and as its value.
const TIME_RE = /^[+-]?(\d+(\.\d*)?|\.\d+)([eE][+-]?\d+)?$/;

export function parseTimes(spec) {
  const out = new Map();
  for (const entry of spec.split(';')) {
    const eq = entry.indexOf('=');
    const model = eq > 0 ? entry.slice(0, eq).trim() : '';
    if (!model) throw new Error(`--times: entry '${entry}' is not <Model>=t1,t2,...`);
    if (out.has(model)) throw new Error(`--times: model '${model}' given twice`);
    const times = [];
    for (const raw of entry.slice(eq + 1).split(',')) {
      const text = raw.trim();
      const value = Number(text);
      if (!TIME_RE.test(text) || !Number.isFinite(value)) {
        throw new Error(`--times: '${text}' (model ${model}) is not a finite decimal number`);
      }
      if (!(value > 0)) {
        throw new Error(`--times: ${text} (model ${model}) must be > 0 (t = 0 is the default render: elapsedSec() is fixedTime || wall clock)`);
      }
      if (times.some((t) => t.value === value)) throw new Error(`--times: ${text} given twice for model ${model}`);
      times.push({ text, value });
    }
    out.set(model, times);
  }
  return out;
}

// --variants (plan F6 Task 1): KHR_materials_variants names per model, kept as written (outer spaces trimmed). A name
// becomes part of a file name (<Model>@variant=<name>.png), so characters Windows forbids in file names are refused, and
// so is "default" (Sample-Viewer's state.variant value for the default materials, module l. 4303).
const UNSAFE_NAME_RE = /[<>:"/\\|?*\x00-\x1f]/;

export function parseVariants(spec) {
  const out = new Map();
  for (const entry of spec.split(';')) {
    const eq = entry.indexOf('=');
    const model = eq > 0 ? entry.slice(0, eq).trim() : '';
    if (!model) throw new Error(`--variants: entry '${entry}' is not <Model>=<name>,<name>,...`);
    if (out.has(model)) throw new Error(`--variants: model '${model}' given twice`);
    const names = [];
    for (const raw of entry.slice(eq + 1).split(',')) {
      const name = raw.trim();
      if (!name) throw new Error(`--variants: empty variant name (model ${model})`);
      if (UNSAFE_NAME_RE.test(name) || name.endsWith('.')) throw new Error(`--variants: '${name}' (model ${model}) cannot be part of a file name`);
      if (name === 'default') throw new Error(`--variants: 'default' (model ${model}) is Sample-Viewer's default-materials value, not a variant`);
      if (names.includes(name)) throw new Error(`--variants: '${name}' given twice for model ${model}`);
      names.push(name);
    }
    out.set(model, names);
  }
  return out;
}

// --background r,g,b (plan F6b Task 3): display values in [0, 1].
export function parseBackground(spec) {
  const parts = spec.split(',').map((s) => s.trim());
  const rgb = parts.map(Number);
  if (rgb.length !== 3 || parts.some((s) => s === '') || rgb.some((v) => !Number.isFinite(v) || v < 0 || v > 1)) {
    throw new Error(`--background: '${spec}' is not r,g,b with values in 0..1`);
  }
  return rgb;
}

// What is wrong with the geometry statistics of a render, or null. `stats` is GltfView.gatherStatistics plus
// splatPrimitives, the KHR_gaussian_splatting primitives with at least one splat on visible nodes (plan F6b Task 3):
// a model with splats needs no face.
export function geometryProblem(stats) {
  const ok = stats && stats.meshCount > 0 && (stats.faceCount > 0 || stats.splatPrimitives > 0);
  return ok ? null : `no geometry rendered: ${JSON.stringify(stats)}`;
}

// The reference name of a variant render (settings.json entry name and <name>.png).
export function variantName(model, variant) {
  return `${model}@variant=${variant}`;
}

// The reference name of a timed render (settings.json entry name and <name>.png).
export function timedName(model, timeText) {
  return `${model}@${timeText}`;
}

export function parseArgs(argv) {
  const a = { models: null, out: null, width: 512, height: 512, mode: 'auto', settings: null, firefox: null, usePunctual: false, times: null, variants: null, renderer: '1.1.0', background: null };
  for (let i = 0; i < argv.length; i++) {
    const k = argv[i];
    if (k === '--use-punctual') { a.usePunctual = true; continue; } // plan F3 Task 7: KHR_lights_punctual on
    const v = () => {
      if (i + 1 >= argv.length) throw new Error(`missing value for ${k}\n${USAGE}`);
      return argv[++i];
    };
    switch (k) {
      case '--models': a.models = v().split(',').map((s) => s.trim()).filter(Boolean); break;
      case '--out': a.out = v(); break;
      case '--width': a.width = Number(v()); break;
      case '--height': a.height = Number(v()); break;
      case '--mode': a.mode = v(); break;
      case '--settings': a.settings = v(); break;
      case '--firefox': a.firefox = v(); break;
      case '--renderer': a.renderer = v(); break;
      case '--background': a.background = parseBackground(v()); break;
      case '--times': a.times = parseTimes(v()); break;
      case '--variants': a.variants = parseVariants(v()); break;
      case '-h': case '--help': throw new Error(USAGE);
      default: throw new Error(`unknown argument '${k}'\n${USAGE}`);
    }
  }
  for (const d of ['width', 'height']) {
    if (!Number.isInteger(a[d]) || a[d] < 1 || a[d] > 8192) throw new Error(`--${d} must be an integer in 1..8192`);
  }
  if (!MODES.includes(a.mode)) throw new Error(`--mode must be one of ${MODES.join(', ')}`);
  if (!Object.hasOwn(RENDERERS, a.renderer)) throw new Error(`--renderer must be one of ${Object.keys(RENDERERS).join(', ')}`);
  if (a.times && a.models) {
    for (const m of a.times.keys()) {
      if (!a.models.includes(m)) throw new Error(`--times: model '${m}' is not in --models`);
    }
  }
  if (a.variants && a.models) {
    for (const m of a.variants.keys()) {
      if (!a.models.includes(m)) throw new Error(`--variants: model '${m}' is not in --models`);
    }
  }
  if (a.variants && a.times) {
    for (const m of a.variants.keys()) {
      if (a.times.has(m)) throw new Error(`--variants: model '${m}' also has --times (render variants at t = 0 only)`);
    }
  }
  return a;
}

// WebGL readPixels returns RGBA rows bottom-up; PNG wants RGB rows top-down.
export function rgbaBottomUpToRgbTopDown(rgba, width, height) {
  const out = new Uint8Array(width * height * 3);
  for (let y = 0; y < height; y++) {
    const src = (height - 1 - y) * width * 4;
    const dst = y * width * 3;
    for (let x = 0; x < width; x++) {
      out[dst + x * 3] = rgba[src + x * 4];
      out[dst + x * 3 + 1] = rgba[src + x * 4 + 1];
      out[dst + x * 3 + 2] = rgba[src + x * 4 + 2];
    }
  }
  return out;
}

const CRC_TABLE = (() => {
  const t = new Uint32Array(256);
  for (let n = 0; n < 256; n++) {
    let c = n;
    for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1;
    t[n] = c >>> 0;
  }
  return t;
})();

function crc32(buf) {
  let c = 0xffffffff;
  for (let i = 0; i < buf.length; i++) c = CRC_TABLE[(c ^ buf[i]) & 0xff] ^ (c >>> 8);
  return (c ^ 0xffffffff) >>> 0;
}

function chunk(type, data) {
  const len = Buffer.alloc(4);
  len.writeUInt32BE(data.length);
  const td = Buffer.concat([Buffer.from(type, 'latin1'), data]);
  const crc = Buffer.alloc(4);
  crc.writeUInt32BE(crc32(td));
  return Buffer.concat([len, td, crc]);
}

// Deterministic 8-bit RGB PNG (filter 0 on every row, zlib level 9, no ancillary chunks).
export function encodePngRgb(rgb, width, height) {
  const stride = width * 3;
  const raw = Buffer.alloc((stride + 1) * height);
  for (let y = 0; y < height; y++) {
    raw[y * (stride + 1)] = 0;
    Buffer.from(rgb.buffer, rgb.byteOffset + y * stride, stride).copy(raw, y * (stride + 1) + 1);
  }
  const ihdr = Buffer.alloc(13);
  ihdr.writeUInt32BE(width, 0);
  ihdr.writeUInt32BE(height, 4);
  ihdr[8] = 8; ihdr[9] = 2; ihdr[10] = 0; ihdr[11] = 0; ihdr[12] = 0;
  return Buffer.concat([
    Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]),
    chunk('IHDR', ihdr),
    chunk('IDAT', zlib.deflateSync(raw, { level: 9 })),
    chunk('IEND', Buffer.alloc(0)),
  ]);
}

// Mean / std-dev over all channel values of an RGB buffer.
export function pixelStats(rgb) {
  let sum = 0, sq = 0;
  for (let i = 0; i < rgb.length; i++) { sum += rgb[i]; sq += rgb[i] * rgb[i]; }
  const n = rgb.length || 1;
  const mean = sum / n;
  return { mean, stdDev: Math.sqrt(Math.max(0, sq / n - mean * mean)) };
}

export function sha256Hex(buf) {
  return crypto.createHash('sha256').update(buf).digest('hex');
}

// Fraction of RGBA pixels where any of R, G, B differs by more than `threshold` between two
// equally sized buffers (alpha ignored). Used to prove a model is on screen: model frame vs. the
// same camera rendering the environment only.
export function differingPixelFraction(rgbaA, rgbaB, threshold) {
  if (rgbaA.length !== rgbaB.length || rgbaA.length % 4 !== 0) {
    throw new Error(`size mismatch: ${rgbaA.length} vs ${rgbaB.length} bytes`);
  }
  const n = rgbaA.length / 4;
  let diff = 0;
  for (let i = 0; i < rgbaA.length; i += 4) {
    if (Math.abs(rgbaA[i] - rgbaB[i]) > threshold || Math.abs(rgbaA[i + 1] - rgbaB[i + 1]) > threshold
      || Math.abs(rgbaA[i + 2] - rgbaB[i + 2]) > threshold) diff++;
  }
  return n ? diff / n : 0;
}
