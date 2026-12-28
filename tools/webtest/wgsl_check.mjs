// Does Firefox (naga) accept every WGSL module that Tint wrote? (plan F10 Task 6)
//
//   python scripts/run_medium.py --timeout 1800 --temp build/f10/tmp -- node tools/webtest/wgsl_check.mjs \
//     --pack <dir>/wgsl.shaderpack [--mode auto|<mode of launch.mjs>] [--timeout <s>] [--firefox <exe>]
//
// Each module is created on a device with the default limits and no optional feature. Prints every message of
// getCompilationInfo() and every validation error, then "<n> modules, <e> errors". This runs the front end and the
// validator of naga. The translation to HLSL starts with a pipeline, so it is not part of this check.
//
// Exit code: runCheck() of shader_check.mjs; a check that cannot see an error fails.
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { runCheck } from './shader_check.mjs';

const WGSL = 3; // the target id in the pack
const BROKEN = '@fragment fn control() -> @location(0) vec4f { return 1u; }';

async function openDevice() {
  const device = await (await navigator.gpu.requestAdapter()).requestDevice();
  window.gpu = { device, errors: [] };
  device.addEventListener('uncapturederror', (e) => window.gpu.errors.push(`uncaptured: ${e.error.message}`));
  device.lost.then((e) => window.gpu.errors.push(`device lost: ${e.message}`));
}

async function createModule(code) {
  const { device, errors } = window.gpu;
  const filters = ['validation', 'out-of-memory', 'internal'];
  for (const f of filters) device.pushErrorScope(f);
  const info = await device.createShaderModule({ code }).getCompilationInfo();
  const messages = info.messages.map((m) => ({ type: m.type, text: `${m.lineNum}:${m.linePos}: ${m.message}` }));
  for (const f of filters) {
    const e = await device.popErrorScope();
    if (e) messages.push({ type: 'error', text: `error scope: ${e.message}` });
  }
  return [...messages, ...errors.splice(0).map((text) => ({ type: 'error', text }))];
}

/** Prints the messages and returns the number of modules with an error. */
export async function checkModules(call, modules, print = console.log) {
  await call(openDevice);
  const failed = (messages) => messages.some((m) => m.type === 'error');
  if (!failed(await call(createModule, BROKEN))) throw new Error('Firefox reports no error for a broken module: nothing is checked');
  let errors = 0;
  for (const m of modules) {
    const messages = await call(createModule, m.source);
    for (const { type, text } of messages) print(`${type} ${m.shader}/${m.key}/${m.entry} ${text}`);
    errors += failed(messages);
  }
  print(`${modules.length} modules, ${errors} errors`);
  return errors;
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  process.exitCode = await runCheck({ argv: process.argv.slice(2), backend: 'webgpu', target: WGSL, prepare: (modules) => modules, check: checkModules });
}
