// The page of the browser tests and of the manual check M9 (plan F17 Task 13).
//
// Every test opens it with ?audioSink=stream: the sound then ends in a MediaStreamAudioDestinationNode behind an analyser, not in
// the speakers, and the test itself calls page.create(). Without the parameter it is for people: buttons, and real devices.
const silent = new URLSearchParams(location.search).get('audioSink') === 'stream';
const { default: create } = await import('./module/audio_page.js');

export const page = globalThis.page = { module: null, analyser: null, frames: 0, ready: false };

const options = {};
if (silent) {
  options.engAudioSink = (context) => {
    page.analyser = new AnalyserNode(context, { fftSize: 16384, smoothingTimeConstant: 0 });
    page.analyser.connect(context.createMediaStreamDestination());
    return page.analyser;
  };
}
const module = page.module = await create(options);

page.status = () => JSON.parse(module.UTF8ToString(module._pageStatus()));
page.create = (bufferMs = 20) => module._pageCreate(bufferMs);
// The loudest frequency and its level.
page.peak = () => {
  const bins = new Float32Array(page.analyser.frequencyBinCount);
  page.analyser.getFloatFrequencyData(bins);
  const top = bins.indexOf(Math.max(...bins));
  return { hz: top * page.analyser.context.sampleRate / page.analyser.fftSize, db: bins[top] };
};
// The recording: its frames, and the frequency from its zero crossings.
page.recording = () => {
  const bytes = module.FS.readFile('/recording.wav');
  const view = new DataView(bytes.buffer, bytes.byteOffset);
  const rate = view.getUint32(24, true), frames = view.getUint32(40, true) / 2; // PCM16, one channel, header of 44 bytes
  const first = [], sample = (i) => view.getInt16(44 + 2 * i, true);
  for (let i = 1; i < frames; ++i) if (sample(i - 1) < 0 && sample(i) >= 0) first.push(i);
  return { bytes: bytes.length, rate, frames, hz: (first.length - 1) * rate / (first.at(-1) - first[0]) };
};

// The frame loop of a host. While C++ is suspended, nothing else enters the module.
let last = performance.now();
const frame = (now) => {
  if (!page.suspended) module._pageUpdate(Math.max(0, now - last) / 1000);
  last = now;
  ++page.frames;
  requestAnimationFrame(frame);
};
requestAnimationFrame(frame);
page.slow = async (ms, wrapped) => { // the frames that were rendered while pageSlow was suspended
  page.suspended = true;
  try {
    return await (wrapped ? module.engAudioCall(() => module._pageSlow(ms)) : module._pageSlow(ms));
  } finally {
    page.suspended = false;
  }
};

if (!silent) {
  page.create();
  const on = (id, f) => document.getElementById(id).addEventListener('click', f);
  let tone = false;
  on('tone', () => module._pageTone(tone = !tone));
  on('suspend', () => (page.status().state === 'Suspended' ? module._pageResume() : module._pageSuspend()));
  on('ask', () => module._pageRequestMicrophone());
  on('record', async () => {
    if (!module._pageOpenCapture(48000, 0)) return;
    module._pageRecord(5);
    for (let left = 200; left > 0 && page.status().capture !== 'Failed'; --left) {
      await new Promise((r) => { setTimeout(r, 100); });
      if (page.status().capture === 'Running' && module.FS.stat('/recording.wav').size >= 44 + 5 * 96000) break;
    }
    if (module._pageStopRecording() > 0) {
      const file = document.getElementById('file');
      file.href = URL.createObjectURL(new Blob([module.FS.readFile('/recording.wav')], { type: 'audio/wav' }));
      file.hidden = false;
    }
    page.lastMessage = page.status().message;
    module._pageCloseCapture();
  });
  setInterval(() => { document.getElementById('status').textContent = `${JSON.stringify(page.status(), null, 1)}\n${page.lastMessage ?? ''}`; }, 250);
}
page.ready = true;
