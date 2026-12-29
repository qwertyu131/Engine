// Step 0 of plan F17 Task 13: what Firefox gives the audio backend. No engine code. Results: docs/spikes/f17-web-audio.md.
//
//   em++ -std=c++20 -O1 -fwasm-exceptions -sSTACK_SIZE=1MB -sJSPI -sJSPI_EXPORTS=slow -sMODULARIZE -sEXPORT_ES6 -sENVIRONMENT=web \
//        tests/web/audio/probe.cpp -o build/f17/probe/probe.js
//   python scripts/run_medium.py --timeout 300 -- node tests/web/audio/probe.mjs build/f17/probe
//
// No sound and no real microphone: firefox.mjs. Exit code: 0 = every part gave an answer that Task 13 can build on.
import { AudioFirefox, serve } from './firefox.mjs';

const dir = process.argv[2];
const html = { type: 'text/html; charset=utf-8', body: '<!doctype html><link rel="icon" href="data:,"><button id="b">start</button>' };
const server = await serve(dir, { '/': () => html });
const firefox = await AudioFirefox.start();
let failed = false;
const report = (part, ok, value) => { failed ||= !ok; console.log(`${ok ? 'ok  ' : 'FAIL'} ${part}: ${JSON.stringify(value)}`); };

// (a) An export outside of JSPI_EXPORTS, 100 times while another one is suspended for 200 ms.
async function nested() {
  const { default: create } = await import('/probe.js');
  const module = await create();
  let calls = 0, wrong = 0, inside = true;
  const slow = module._slow(200).then((r) => { inside = false; return r; });
  while (calls < 100) {
    await new Promise((r) => { setTimeout(r, 1); });
    if (!inside) break;
    wrong += module._quick(calls++);
  }
  return { calls, wrong, slow: await slow, after: module._quick(7) };
}

// (b) Blocks by postMessage to an AudioWorklet that asks for more; the page works for 4 ms in each frame and for 50 ms once per second.
async function queue(targetMs, seconds) {
  const source = `registerProcessor('probe', class extends AudioWorkletProcessor {
    constructor(o) { super(); this.target = o.processorOptions.target; this.q = []; this.have = 0; this.asked = 0; this.at = 0;
      this.gaps = 0; this.gapFrames = 0; this.frames = 0; this.started = false; this.low = 1e9;
      this.port.onmessage = ({ data }) => { if (data === 'report') this.port.postMessage({ gaps: this.gaps, gapFrames: this.gapFrames, frames: this.frames, low: this.low });
        else { this.q.push(data); this.have += data.length; this.asked -= data.length; if (this.have >= this.target) this.started = true; } }; }
    process(i, [[out]]) {
      if (this.started) { this.low = Math.min(this.low, this.have); this.frames += out.length;
        if (this.have < out.length) { ++this.gaps; this.gapFrames += out.length; } else for (let n = 0; n < out.length;) {
          const b = this.q[0], c = Math.min(out.length - n, b.length - this.at); out.set(b.subarray(this.at, this.at + c), n);
          n += c; this.at += c; this.have -= c; if (this.at === b.length) { this.q.shift(); this.at = 0; } } }
      const need = this.target - this.have - this.asked; if (need >= 512) { this.asked += need; this.port.postMessage(need); }
      return true; } });`;
  const context = new AudioContext({ sampleRate: 48000 });
  await context.audioWorklet.addModule(URL.createObjectURL(new Blob([source], { type: 'text/javascript' })));
  const node = new AudioWorkletNode(context, 'probe', { numberOfInputs: 0, processorOptions: { target: targetMs * 48 } });
  node.connect(context.createMediaStreamDestination());
  let result;
  node.port.onmessage = ({ data }) => { if (typeof data === 'number') node.port.postMessage(new Float32Array(data).fill(0.1)); else result(data); };
  const busy = (ms) => { for (const end = performance.now() + ms; performance.now() < end;); };
  let frames = 0, running = true, longest = 0, last = performance.now();
  const frame = () => { const now = performance.now(); longest = Math.max(longest, now - last); last = now; busy(++frames % 60 === 0 ? 50 : 4); if (running) requestAnimationFrame(frame); };
  requestAnimationFrame(frame);
  await new Promise((r) => { setTimeout(r, seconds * 1000); });
  running = false;
  const r = await new Promise((resolve) => { result = resolve; node.port.postMessage('report'); });
  await context.close();
  return { targetMs, gaps: r.gaps, gapMs: r.gapFrames / 48, lowestMs: Math.round(r.low / 4.8) / 10, playedSeconds: Math.round(r.frames / 4800) / 10,
    framesPerSecond: Math.round(frames / seconds), longestFrameMs: Math.round(longest) };
}

// (c) The microphone: what the page sees.
async function microphone() {
  const r = { permission: null, error: null };
  try { r.permission = (await navigator.permissions.query({ name: 'microphone' })).state; } catch (e) { r.permission = e.name; }
  try {
    const stream = await navigator.mediaDevices.getUserMedia({ audio: { echoCancellation: false } });
    const [track] = stream.getTracks();
    r.track = { label: track.label, settings: track.getSettings() };
    const context = new AudioContext();
    const analyser = new AnalyserNode(context, { fftSize: 8192 });
    const source = context.createMediaStreamSource(stream);
    source.connect(analyser).connect(context.createMediaStreamDestination());
    await context.resume();
    await new Promise((resolve) => { setTimeout(resolve, 1000); });
    const bins = new Float32Array(analyser.frequencyBinCount);
    analyser.getFloatFrequencyData(bins);
    r.rate = context.sampleRate;
    r.toneHz = Math.round(bins.indexOf(Math.max(...bins)) * context.sampleRate / analyser.fftSize);
    track.stop();
    await context.close();
    r.permissionAfter = (await navigator.permissions.query({ name: 'microphone' })).state;
  } catch (e) { r.error = e.name; r.message = e.message; }
  r.devices = (await navigator.mediaDevices.enumerateDevices()).map((d) => ({ kind: d.kind, id: d.deviceId.length, named: d.label !== '' })) /* the outputs are real: no names in a log */;
  return r;
}

try {
  console.log(`${firefox.version}, ${firefox.mode}`);
  const local = `${server.url}/`;
  {
    const page = await firefox.page(local);
    const r = await firefox.run(page, nested);
    report('(a) export during a suspended one', r.calls > 20 && r.wrong === 0 && r.slow === 0 && r.after === 0, r);
    await page.close();
  }
  {
    const page = await firefox.page(local);
    const state = async (resume) => {
      globalThis.context ??= new AudioContext();
      if (resume) context.resume(); // without a gesture its promise stays open
      await new Promise((r) => { setTimeout(r, 1000); });
      return context.state;
    };
    const r = { created: await firefox.run(page, state, false), resumed: await firefox.run(page, state, true) };
    await page.click('#b');
    r.afterClick = await firefox.run(page, state, false);
    r.resumedAfterClick = await firefox.run(page, state, true);
    report('autoplay rule', r.created === 'suspended' && r.resumed === 'suspended' && r.resumedAfterClick === 'running', r);
    report('facts', true, await firefox.run(page, () => ({ setSinkId: 'setSinkId' in AudioContext.prototype, rate: context.sampleRate })));
    for (const ms of [60, 100, 200]) {
      const q = await firefox.run(page, queue, ms, 10);
      report('(b) postMessage queue', q.playedSeconds > 8, q);
    }
    await page.close();
  }
  {
    await firefox.useFakeMicrophone();
    const page = await firefox.page(local, { microphone: true });
    const denied = await firefox.run(page, microphone);
    report('(c) permission "deny"', denied.error === 'NotAllowedError' && denied.permission === 'denied', denied);
    await firefox.setMicrophone('allow');
    const fake = await firefox.run(page, microphone);
    report('(c) fake microphone', !fake.error && fake.toneHz > 0, fake);
    await firefox.setMicrophone('deny');
    const again = await firefox.run(page, microphone);
    report('(c) "deny" again', again.error === 'NotAllowedError', again);
    await page.close();
  }
  {
    const page = await firefox.page(local.replace('127.0.0.1', 'audio-test.example'));
    const r = await firefox.run(page, () => ({ secure: isSecureContext, mediaDevices: !!navigator.mediaDevices, worklet: 'audioWorklet' in AudioContext.prototype }));
    report('http page with another name', !r.secure, r);
  }
} catch (e) {
  failed = true;
  console.log('FAIL', e);
} finally {
  await firefox.close();
  await server.close();
}
process.exitCode = failed ? 1 : 0;
