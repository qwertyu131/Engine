// Does isFallbackAdapter tell the hardware adapter from the software one? (plan F10 Task 12, D9; the control of
// docs/spikes/2026-12-f10-browser.md.) The same compute work on the normal and on the forced fallback adapter:
//
//   python scripts/run_medium.py --timeout 300 --temp build/f10/tmp -- node tools/webtest/adapter_control.mjs [mode]
//
// Exit 0: the flag is false and true, and the fallback adapter needs at least 5 times as long. Else 1. The load of the machine
// changes the times, so the factor is far below the measured one (about 60).
import { closeFirefox, launchFirefox, MODES, serve } from './launch.mjs';

// On each adapter: 2 dispatches of 65535 x 64 invocations with 2000 steps, 3 times.
async function measure() {
  const code = `@group(0) @binding(0) var<storage, read_write> result: array<f32, 64>;
    @compute @workgroup_size(64) fn main(@builtin(global_invocation_id) id: vec3u, @builtin(local_invocation_index) i: u32) {
      var v = f32(id.x);
      for (var n = 0u; n < 2000u; n++) { v = sin(v + 1.0); }
      result[i] = v;
    }`;
  const adapters = [];
  for (const forceFallbackAdapter of [false, true]) {
    const adapter = await navigator.gpu.requestAdapter({ forceFallbackAdapter });
    const device = await adapter.requestDevice();
    const pipeline = device.createComputePipeline({ layout: 'auto', compute: { module: device.createShaderModule({ code }) } });
    const buffer = device.createBuffer({ size: 256, usage: GPUBufferUsage.STORAGE });
    const group = device.createBindGroup({ layout: pipeline.getBindGroupLayout(0), entries: [{ binding: 0, resource: { buffer } }] });
    const ms = [];
    for (let run = 0; run < 3; ++run) {
      const encoder = device.createCommandEncoder();
      const pass = encoder.beginComputePass();
      pass.setPipeline(pipeline);
      pass.setBindGroup(0, group);
      pass.dispatchWorkgroups(65535);
      pass.dispatchWorkgroups(65535);
      pass.end();
      const begin = performance.now();
      device.queue.submit([encoder.finish()]);
      let done = false;
      const wait = device.queue.onSubmittedWorkDone().then(() => { done = true; });
      while (!done) { // Firefox looks for finished work every 100 ms and at each submit
        device.queue.submit([]);
        await new Promise((resolve) => { setTimeout(resolve, 1); });
      }
      await wait;
      ms.push(Math.round(performance.now() - begin));
    }
    adapters.push({ forceFallbackAdapter, isFallbackAdapter: adapter.info.isFallbackAdapter, ms });
    device.destroy();
  }
  return adapters;
}

const mode = process.argv[2] ?? MODES[0];
const server = await serve(import.meta.dirname, { '/': () => ({ type: 'text/html; charset=utf-8', body: '<!doctype html><link rel="icon" href="data:,">' }) });
let firefox;
try {
  firefox = await launchFirefox({ mode });
  const page = await firefox.browser.newPage();
  await page.goto(`${server.url}/`, { waitUntil: 'load' });
  const [normal, fallback] = await page.evaluate(measure);
  for (const a of [normal, fallback]) console.log(`${firefox.version}, ${mode}: ${JSON.stringify(a)}`);
  const factor = Math.min(...fallback.ms) / Math.max(...normal.ms);
  const ok = normal.isFallbackAdapter === false && fallback.isFallbackAdapter === true && factor >= 5;
  console.log(`adapter control: the fallback adapter is ${factor.toFixed(1)} times slower, ${ok ? 'PASS' : 'FAIL'}`);
  process.exitCode = ok ? 0 : 1;
} finally {
  if (firefox) await closeFirefox(firefox.browser);
  await server.close();
}
