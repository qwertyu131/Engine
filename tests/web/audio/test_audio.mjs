// The audio library in the installed Firefox (plan F17 Task 13): page.html with the program page.cpp. No sound and no real
// microphone: firefox.mjs. A missing Firefox fails.
//
//   python scripts/run_medium.py --timeout 900 --temp build/f17/tmp -- node --test tests/web/audio/test_audio.mjs
//
// ENG_AUDIO_PAGE: the directory of audio_page.js. ENG_AUDIO_STEADY=1: only the run of 30 s, which needs a quiet machine.
import assert from 'node:assert/strict';
import path from 'node:path';
import { after, before, test } from 'node:test';
import { fileURLToPath } from 'node:url';
import { answerFile } from '../../../tools/webtest/launch.mjs';
import { AudioFirefox, serve } from './firefox.mjs';

const HERE = path.dirname(fileURLToPath(import.meta.url));
const MODULE = process.env.ENG_AUDIO_PAGE ?? path.join(HERE, '../../../build/web-webgpu/tests/web/audio');
const STEADY = process.env.ENG_AUDIO_STEADY === '1';
const DENIED = 'microphone: access denied by the system';

let firefox, server;
before(async () => {
  server = await serve(HERE, { '/module/': (req, name) => answerFile(MODULE, name) });
  firefox = await AudioFirefox.start();
  console.log(`${firefox.version}, ${firefox.mode}`);
});
after(async () => {
  if (firefox) await firefox.close();
  await server?.close();
});

async function fakeMicrophone(permission) {
  await firefox.useFakeMicrophone();
  await firefox.setMicrophone(permission);
}

const sleep = (ms) => new Promise((r) => { setTimeout(r, ms); });

// A page with an Audio, closed after f. run(f, ...) evaluates in it, status() is pageStatus of page.cpp; its `events` are all since
// the start.
async function inPage(options, f) {
  const url = `${options.insecure ? server.url.replace('127.0.0.1', 'audio-test.example') : server.url}/page.html?audioSink=stream`;
  const page = await firefox.page(url, options);
  let events = '';
  const p = {
    run: (g, ...args) => firefox.run(page, g, ...args),
    click: () => page.click('#status'), // no button: only the gesture counts
    async status() {
      const s = await p.run(() => window.page.status());
      events = `${events} ${s.events ?? ''}`.trim();
      return { ...s, events };
    },
    async until(what, ok, seconds = 20) {
      const end = Date.now() + seconds * 1000;
      for (;;) {
        const s = await p.status();
        if (await ok(s)) return s;
        if (Date.now() > end) assert.fail(`not within ${seconds} s: ${what}; last: ${JSON.stringify(s)}`);
        await sleep(50);
      }
    },
  };
  try {
    for (let left = 400; !(await p.run(() => window.page?.ready ?? false)); --left) {
      assert.ok(left > 0, 'the module was not loaded within 20 s');
      await sleep(50);
    }
    if (options.create !== false) assert.equal(await p.run((ms) => window.page.create(ms), options.bufferMs ?? 20), 1);
    await f(p);
    await p.run(() => { page.module._pageDestroy(); });
    assert.equal(await p.run(() => micTracks.filter((t) => t.readyState !== 'ended').length), 0, 'a microphone track is still open');
  } finally {
    await page.close();
  }
}
const running = async (p) => { await p.click(); return p.until('Running', (s) => s.state === 'Running'); };
const it = STEADY ? () => {} : test;

if (STEADY) {
  test('30 s without a gap: the queue, a stream that is decoded in update, a page that draws 60 frames per second', async () => {
    await inPage({}, async (p) => {
      await p.run(() => { page.module._pageTone(1); });
      const start = await running(p);
      const framesAtStart = await p.run(() => page.frames);
      await sleep(30000);
      const s = await p.status();
      const seconds = (s.clock - start.clock) / 48000;
      console.log(`steady: ${seconds.toFixed(1)} s, ${s.underruns} underruns, ${s.starved} starved blocks, `
        + `${((await p.run(() => page.frames) - framesAtStart) / 30).toFixed(0)} frames per second`);
      assert.ok(seconds > 29 && seconds < 32, `${seconds} s of sound`);
      assert.equal(s.underruns, 0);
      assert.equal(s.starved, 0);
    });
  });
}

it('blocked until a gesture, then a 440 Hz tone; no stream is opened', () => inPage({}, async (p) => {
  await p.run(() => { page.module._pageTone(1); });
  await sleep(1000);
  const blocked = await p.status();
  assert.equal(blocked.state, 'Blocked');
  assert.equal(blocked.clock, 0);
  assert.match(blocked.events, /StateChanged/);
  const started = await running(p);
  await p.until('one second of sound', (s) => s.clock > started.clock + 48000);
  const { hz, db } = await p.run(() => page.peak());
  assert.ok(Math.abs(hz - 440) <= 12, `${hz} Hz`);
  assert.ok(db > -40, `${db} dB`);
  assert.equal(await p.run(() => micCalls), 0);
  assert.equal((await p.status()).defaults, 0); // the engine must not open the output a second time (decision D14)
}));

it('Audio::resume from a gesture unblocks too', () => inPage({}, async (p) => {
  await p.until('Blocked', (s) => s.state === 'Blocked');
  await p.run(() => {
    for (const type of ['pointerdown', 'pointerup', 'mousedown']) addEventListener(type, (e) => e.stopImmediatePropagation(), true);
    document.getElementById('status').onclick = () => page.module._pageResume();
  });
  await running(p);
}));

it('suspend stops the clock, resume goes on', () => inPage({}, async (p) => {
  await running(p);
  await p.run(() => { page.module._pageSuspend(); });
  const stopped = await p.status();
  assert.equal(stopped.state, 'Suspended');
  await sleep(700);
  assert.equal((await p.status()).clock, stopped.clock);
  await p.run(() => { page.module._pageResume(); });
  await p.until('the clock runs again', (s) => s.state === 'Running' && s.clock > stopped.clock + 24000);
}));

it('no call into the module while another one is suspended', () => inPage({ bufferMs: 50 }, async (p) => {
  const start = await running(p);
  await p.until('sound', (s) => s.clock > start.clock + 9600);
  assert.ok(await p.run(() => page.slow(400, false)) > 0, 'the control sees nothing: this test proves nothing');
  assert.equal(await p.run(() => page.slow(400, true)), 0);
  const now = await p.status(); // and what was asked for meanwhile was not forgotten
  await p.until('the clock runs again', (s) => s.clock > now.clock + 24000);
  assert.ok((await p.status()).underruns > 0, 'a gap of 300 ms was not counted');
}));

it('an output device that is not in the list: refused, and the sound goes on', () => inPage({}, async (p) => {
  const start = await running(p);
  assert.equal(await p.run(() => page.module._pageUseOutput(0)), 0);
  const s = await p.status();
  assert.match(s.error, /^audio: this output device is not there/);
  await p.until('sound', (now) => now.state === 'Running' && now.clock > start.clock + 24000);
}));

it('a page that may not load the worklet (Content-Security-Policy): no output, no crash, no endless tries', () => inPage({ create: false }, async (p) => {
  await p.run(() => {
    window.tries = 0;
    AudioWorklet.prototype.addModule = () => { ++window.tries; return Promise.reject(new DOMException('blocked', 'AbortError')); };
    page.create(20);
  });
  await p.until('NoDevice', (s) => s.state === 'NoDevice');
  await sleep(2500); // the engine looks for devices once per second
  assert.equal((await p.status()).state, 'NoDevice');
  assert.equal(await p.run(() => window.tries), 1);
}));

it('an http page: no worklet, no microphone, clear texts', () => inPage({ insecure: true }, async (p) => {
  await p.until('NoDevice', (s) => s.state === 'NoDevice');
  assert.equal(await p.run(() => page.module._pageOpenCapture(48000, 0)), 1);
  const s = await p.until('the refusal', (now) => now.capture === 'Failed');
  assert.equal(s.failure, 'NotSecureContext');
  assert.equal(s.message, 'microphone: this page is not a secure context (use https or localhost)');
  assert.equal(await p.run(() => micCalls), 0);
}));

it('refused: before, by the open call', async () => {
  await fakeMicrophone('deny');
  await inPage({ microphone: true }, async (p) => {
    await p.until('Denied', (s) => s.permission === 'Denied');
    assert.equal(await p.run(() => page.module._pageOpenCapture(48000, 0)), 0);
    assert.equal((await p.status()).error, DENIED);
    assert.equal(await p.run(() => micCalls), 0);
    await p.run(() => { page.module._pageRequestMicrophone(); });
    await p.until('an answer', (s) => /MicPermissionChanged.*MicPermissionChanged/.test(s.events));
    assert.equal((await p.status()).permission, 'Denied');
  });
  await firefox.setMicrophone('allow');
  await inPage({ microphone: true }, async (p) => {
    await p.until('Granted', (s) => s.permission === 'Granted');
    await firefox.setMicrophone('deny'); // without an event: only the open call finds out
    assert.equal(await p.run(() => page.module._pageOpenCapture(48000, 0)), 1);
    const s = await p.until('the refusal', (now) => now.capture === 'Failed');
    assert.equal(s.failure, 'PermissionDenied');
    assert.equal(s.message, DENIED);
    assert.equal(s.events.split('CaptureFailed').length, 2, s.events);
  });
});

it('never answered: the state stays, nothing hangs, openCapture does not ask', async () => {
  await fakeMicrophone('ask');
  await inPage({ microphone: true }, async (p) => {
    await sleep(500);
    assert.equal(await p.run(() => page.module._pageOpenCapture(48000, 0)), 0);
    assert.equal((await p.status()).error, 'microphone: permission was not asked; call requestMicrophone() first');
    assert.equal(await p.run(() => micCalls), 0);
    await running(p);
    await p.run(() => { page.module._pageRequestMicrophone(); });
    const asked = await p.status();
    await p.until('the clock goes on', (s) => s.clock > asked.clock + 48000);
    assert.equal((await p.status()).permission, 'NotAsked');
    assert.equal(await p.run(() => micCalls), 1);
  });
});

// permissions.query for the microphone is refused, as in a browser that does not know the name. The fake microphone would open
// without a prompt, so the counter tells whether openCapture had made a browser ask (decision A5).
it('a browser that does not tell the permission: openCapture works only after a request', async () => {
  await fakeMicrophone('allow');
  await inPage({ microphone: true, create: false }, async (p) => {
    await p.run(() => {
      window.queries = 0;
      navigator.permissions.query = () => { ++window.queries; return Promise.reject(new TypeError('microphone is not a name')); };
      page.create(20);
    });
    await p.until('the query', () => p.run(() => window.queries > 0));
    await sleep(300);
    assert.equal(await p.run(() => page.module._pageOpenCapture(48000, 0)), 0);
    assert.equal((await p.status()).permission, 'NotAsked');
    assert.equal((await p.status()).error, 'microphone: permission was not asked; call requestMicrophone() first');
    assert.equal(await p.run(() => micCalls), 0);
    await running(p);
    await p.run(() => { page.module._pageRequestMicrophone(); });
    await p.until('Granted', (s) => s.permission === 'Granted');
    assert.equal(await p.run(() => page.module._pageOpenCapture(48000, 0)), 1);
    await p.until('CaptureStarted', (s) => s.capture === 'Running');
  });
  await inPage({ microphone: true, create: false }, async (p) => { // a request without an answer about the permission
    await p.run(() => {
      navigator.permissions.query = () => Promise.reject(new TypeError('microphone is not a name'));
      navigator.mediaDevices.getUserMedia = () => Promise.reject(new DOMException('no microphone', 'NotFoundError'));
      page.create(20);
    });
    assert.equal(await p.run(() => page.module._pageOpenCapture(48000, 0)), 0);
    await p.run(() => { page.module._pageRequestMicrophone(); });
    await p.until('Unknown', (s) => s.permission === 'Unknown');
    assert.equal(await p.run(() => page.module._pageOpenCapture(48000, 0)), 1); // now the attempt tells
    assert.equal((await p.until('the refusal', (s) => s.capture === 'Failed')).failure, 'NoDevice');
  });
});

for (const rate of [48000, 16000]) {
  it(`two seconds of the fake microphone, ${rate} Hz`, async () => {
    await fakeMicrophone('allow');
    await inPage({ microphone: true }, async (p) => {
      await running(p);
      await p.until('Granted', (s) => s.permission === 'Granted');
      await p.run(() => { page.module._pageRequestMicrophone(); });
      await p.until('the request is over', () => p.run(() => micTracks.length === 1 && micTracks[0].readyState === 'ended'));
      assert.equal(await p.run((r) => page.module._pageOpenCapture(r, 1), rate), 1);
      const open = await p.until('CaptureStarted', (s) => s.capture === 'Running');
      assert.match(open.processing, /^(none|browser: (echo|noise|gain)(, (noise|gain))*)$/);
      assert.equal(await p.run(() => page.module._pageRecord(2)), 1);
      await p.until('level', (s) => s.peak > 0.01);
      const size = 44 + 2 * 2 * rate;
      await p.until('the file', () => p.run((n) => page.module.FS.stat('/recording.wav').size >= n, size), 30);
      assert.equal(await p.run(() => page.module._pageStopRecording()), 2 * rate);
      const file = await p.run(() => page.recording());
      console.log(`recording: ${JSON.stringify(file)}, processing "${open.processing}"`);
      assert.equal(file.bytes, size);
      assert.equal(file.rate, rate);
      assert.equal(file.frames, 2 * rate);
      assert.ok(Math.abs(file.hz - 1000) <= 15, `${file.hz} Hz; the fake microphone of Firefox gives 1000 Hz`);
      const listed = await p.status(); // the browser names the devices now, and in Firefox 162 nobody can choose the output
      assert.ok(listed.inputs > 0 && listed.namedDevices > 0 && listed.defaults === 0);
      if (!(await p.run(() => 'setSinkId' in AudioContext.prototype))) {
        assert.equal(await p.run(() => page.module._pageUseOutput(1)), 0);
        assert.equal((await p.status()).error, 'audio: this browser cannot choose the output device');
        assert.equal((await p.status()).state, 'Running');
      }
      await p.run(() => { page.module._pageCloseCapture(); });
      assert.ok(await p.run(() => micTracks.every((t) => t.readyState === 'ended')));
      assert.equal(await p.run(() => page.module._pageOpenCapture(48000, 0)), 1); // and again
      await p.until('CaptureStarted again', (s) => s.capture === 'Running' && s.peak > 0.01);
    });
  });
}

// The fake device of Firefox processes nothing, and getSettings() of its track says so at any wish. This stand-in, in the page, makes
// the track tell what was asked for last, as a real one does. The real calls still run below it: Firefox checks the constraints.
//   window.answer   'does it', 'ignores' (yes, but nothing changes) or 'refuses'
//   window.answers  the number of applyConstraints that came back
const tellsItsSteps = () => {
  window.answer = 'does it';
  window.answers = 0;
  const steps = new WeakMap(), devices = navigator.mediaDevices, track = MediaStreamTrack.prototype;
  const { getSettings, applyConstraints } = track, getUserMedia = devices.getUserMedia;
  const of = ({ echoCancellation, noiseSuppression, autoGainControl }) => ({ echoCancellation, noiseSuppression, autoGainControl });
  devices.getUserMedia = async (c) => {
    const stream = await getUserMedia.call(devices, c);
    steps.set(stream.getAudioTracks()[0], of(c.audio));
    return stream;
  };
  track.getSettings = function () { return { ...getSettings.call(this), ...steps.get(this) }; };
  track.applyConstraints = async function (c) {
    try {
      if (window.answer === 'refuses') throw new DOMException('no', 'OverconstrainedError');
      await applyConstraints.call(this, c);
      if (window.answer === 'does it') steps.set(this, of(c));
    } finally {
      ++window.answers;
    }
  };
};

it('echo, noise and gain are switched while the microphone is open and recorded; the text is what the browser says', async () => {
  await fakeMicrophone('allow');
  await inPage({ microphone: true }, async (p) => {
    await running(p);
    await p.until('Granted', (s) => s.permission === 'Granted');
    await p.run(tellsItsSteps);
    assert.equal(await p.run(() => page.module._pageOpenCapture(48000, 0)), 1);
    const open = await p.until('CaptureStarted', (s) => s.capture === 'Running');
    assert.equal(open.processing, 'none');
    assert.equal(await p.run(() => page.module._pageRecord(60)), 1);
    const start = await p.run(() => performance.now());
    const change = async (steps, answer = 'does it') => {
      const before = await p.run((a) => { window.answer = a; return window.answers; }, answer);
      assert.equal(await p.run((s) => page.module._pageSetProcessing(...s), steps), 1);
      await p.until('the answer', async () => await p.run(() => window.answers) === before + 1);
      await sleep(200);
      const now = await p.status();
      assert.equal(now.capture, 'Running');
      return now.processing;
    };
    assert.equal(await change([0, 1, 0]), 'browser: noise');
    assert.equal(await change([1, 1, 1]), 'browser: echo, noise, gain');
    assert.equal(await change([0, 0, 1], 'refuses'), 'browser: echo, noise, gain');
    assert.equal(await change([0, 0, 1], 'ignores'), 'browser: echo, noise, gain');
    assert.equal(await change([0, 0, 1]), 'browser: gain');
    assert.equal(await change([0, 0, 0]), 'none');
    // The cvars do the same as the call.
    await p.run(() => page.module._pageNoiseCvar(1));
    await p.until('noise suppression by its cvar', (s) => s.processing === 'browser: noise');
    await p.run(() => page.module._pageNoiseCvar(0));
    await p.until('and off', (s) => s.processing === 'none');
    // Several at once: the last one counts.
    await p.run(() => { for (const s of [[1, 0, 0], [0, 1, 0], [0, 0, 1]]) page.module._pageSetProcessing(...s); });
    await p.until('the last one', (s) => s.processing === 'browser: gain');
    // One stream from the start to the end, and a recording without a gap.
    const seconds = (await p.run(() => performance.now()) - start) / 1000;
    const recorded = await p.run(() => page.module._pageStopRecording()) / 48000;
    console.log(`recorded ${recorded.toFixed(2)} s in ${seconds.toFixed(2)} s`);
    assert.ok(Math.abs(recorded - seconds) < 0.5, `${recorded} s recorded in ${seconds} s`);
    assert.equal(await p.run(() => micTracks.length), 1);
    assert.equal((await p.status()).events.split('CaptureStarted').length, 2);
  });
});

it('a switch before the microphone runs is done at its start', async () => {
  await fakeMicrophone('allow');
  await inPage({ microphone: true }, async (p) => {
    await running(p);
    await p.until('Granted', (s) => s.permission === 'Granted');
    await p.run(tellsItsSteps);
    await p.run(() => { page.module._pageOpenCapture(48000, 0); page.module._pageSetProcessing(0, 1, 1); });
    await p.until('the steps', (s) => s.capture === 'Running' && s.processing === 'browser: noise, gain');
  });
});

it('an answer that comes too late closes the microphone and says nothing', async () => {
  await fakeMicrophone('allow');
  await inPage({ microphone: true }, async (p) => {
    await p.until('Granted', (s) => s.permission === 'Granted');
    await p.run(() => { page.module._pageOpenCapture(48000, 0); page.module._pageCloseCapture(); });
    await p.until('the stream came and ended', () => p.run(() => micTracks.length === 1 && micTracks[0].readyState === 'ended'));
    await sleep(300);
    assert.doesNotMatch((await p.status()).events, /Capture/);
    await p.run(() => { page.module._pageRequestMicrophone(); page.module._pageOpenCapture(48000, 0); page.module._pageDestroy(); });
    await p.until('both ended', () => p.run(() => micTracks.length === 3 && micTracks.every((t) => t.readyState === 'ended')));
  });
});

it('the microphone goes away; the permission is taken away', async () => {
  await fakeMicrophone('allow');
  for (const [permission, failure, message] of [['allow', 'DeviceLost', 'microphone: device lost'], ['deny', 'PermissionDenied', DENIED]]) {
    await firefox.setMicrophone('allow');
    await inPage({ microphone: true }, async (p) => {
      await running(p);
      await p.until('Granted', (s) => s.permission === 'Granted');
      await p.run(() => { page.module._pageOpenCapture(48000, 0); });
      await p.until('CaptureStarted', (s) => s.capture === 'Running');
      await firefox.setMicrophone(permission);
      await p.run(() => { micTracks[0].stop(); micTracks[0].dispatchEvent(new Event('ended')); }); // as the browser does it
      const s = await p.until('the end', (now) => now.capture === 'Failed');
      assert.equal(s.failure, failure);
      assert.equal(s.message, message);
      assert.equal(s.events.split('CaptureFailed').length, 2, s.events);
    });
  }
});
