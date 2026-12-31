// The browser side of WebBackend.cpp (plan F17 Task 13), an Emscripten --js-library: Web Audio, getUserMedia, permissions, devices.
//
// Nothing here waits: a function that C++ calls starts something, and the answer comes later as engAudioEvent. JavaScript enters C++
// at three places, engAudioPump, engAudioFeed and engAudioEvent, which never suspend and are not in JSPI_EXPORTS. While another
// export is suspended they must not run (plan F10, Review Focus 6): the page puts its awaited calls into
//
//   await Module.engAudioCall(() => Module._frame());
//
// and what comes meanwhile is noted and done right after that call has returned. Without that the sound would go on during the call;
// it is a rule for the C stack, not for the sound.
//
// Module.engAudioSink: optional, (context) => the AudioNode that gets the sound instead of context.destination.
addToLibrary({
  $EngAudio__deps: ['$stringToNewUTF8', '$UTF8ToString', '$EngAudioWorklet', 'free'],
  $EngAudio__postset: "Module['engAudioCall'] = EngAudio.call;",
  $EngAudio: {
    // The values of BackendEvent::Type, CaptureFailure and MicPermission; WebBackend.cpp checks them.
    Event: { ListChanged: 0, OutputStopped: 2, CaptureStarted: 3, CaptureFailed: 4, CaptureStopped: 5, Blocked: 6, Unblocked: 7, Permission: 10 },
    Failure: { None: 0, PermissionDenied: 1, NotSecureContext: 3, NoDevice: 5, DeviceBusy: 6, DeviceLost: 7, Unsupported: 8 },
    Permission: { Unknown: 0, NotAsked: 2, Granted: 3, Denied: 4 },

    backends: new Map(), // the address of the C++ object -> its state here
    busy: 0,
    notes: [],

    async call(f) {
      ++EngAudio.busy;
      try {
        return await f();
      } finally {
        if (--EngAudio.busy === 0) {
          for (const note of EngAudio.notes.splice(0)) note();
        }
      }
    },
    // f enters C++: now, or after the suspended call. `alive`: is it still wanted then?
    enter(alive, f) {
      const run = () => { if (alive()) f(); };
      if (EngAudio.busy > 0) EngAudio.notes.push(run);
      else run();
    },
    event(b, type, failure = 0, text = '', alive = () => true) {
      EngAudio.enter(() => !b.closed && alive(), () => {
        const p = stringToNewUTF8(text);
        _engAudioEvent(b.self, type, failure, p);
        _free(p);
      });
    },

    workletUrl() {
      return EngAudio.url ??= URL.createObjectURL(new Blob([EngAudioWorklet], { type: 'text/javascript' }));
    },

    // ----------------------------------------------------------------------------------------------- gesture
    // A context waits for a gesture until it runs. pointerup and not pointerdown is the gesture of a finger.
    gestures: ['pointerdown', 'pointerup', 'keydown'],
    listen(b, on) {
      if (b.listening === on) return;
      b.listening = on;
      for (const type of EngAudio.gestures) (on ? addEventListener : removeEventListener)(type, b.wake, true);
    },
    wake(b) {
      if (b.out && !b.suspended) b.out.resume();
      b.capture?.context?.resume();
    },
    state(b) { // Blocked and Unblocked
      if (b.closed || !b.out) return;
      const waits = b.out.state !== 'running';
      if (waits && (b.suspended || b.resuming)) return; // by the host
      if (waits !== b.blocked) {
        b.blocked = waits;
        EngAudio.event(b, waits ? EngAudio.Event.Blocked : EngAudio.Event.Unblocked);
      }
      EngAudio.listen(b, waits || (b.capture?.context?.state === 'suspended'));
    },

    // ------------------------------------------------------------------------------------------------ output
    // Returns an error text, or ''.
    openOutput(b, rate, channels, target, device) {
      EngAudio.closeOutput(b);
      if (!globalThis.AudioContext) return 'this program does not run in a browser with Web Audio';
      if (!globalThis.isSecureContext) return 'this page is not a secure context (use https or localhost)';
      if (b.broken) return b.broken;
      if (device && !AudioContext.prototype.setSinkId) return 'this browser cannot choose the output device';
      const node = { rate, channels, target, owed: 0 };
      try {
        if (!b.out) { // one for the whole life of the backend: a new one could need a new gesture
          b.out = new AudioContext({ sampleRate: rate });
          b.out.onstatechange = () => EngAudio.state(b);
          b.loaded = b.out.audioWorklet.addModule(EngAudio.workletUrl());
          b.sink = Module['engAudioSink']?.(b.out);
        }
        if (!b.sink) {
          const most = b.out.destination.maxChannelCount;
          if (channels === 8 && most < 8) return `the output has ${most} channels, and a browser has no rule to mix 8 down`;
          b.out.destination.channelCount = Math.min(channels, most);
        }
      } catch (e) {
        return e.message;
      }
      b.node = node;
      const mine = () => b.node === node;
      const fail = (e) => EngAudio.event(b, EngAudio.Event.OutputStopped, 0, e.message, mine);
      if (AudioContext.prototype.setSinkId && b.out.sinkId !== device) b.out.setSinkId(device).catch((e) => { if (device) fail(e); });
      b.loaded.then(() => {
        if (b.closed || !mine()) return;
        node.worklet = new AudioWorkletNode(b.out, 'eng-audio-out',
          { numberOfInputs: 0, outputChannelCount: [channels], processorOptions: { target } });
        node.worklet.port.onmessage = ({ data }) => {
          b.underruns += data.gaps ? 1 : 0;
          node.owed += data.need ?? 0;
          EngAudio.serve(b);
        };
        node.worklet.connect(b.sink ?? b.out.destination);
      }).catch((e) => { // for example the page's Content-Security-Policy: another try gives the same
        fail(e);
        if (b.closed || b.broken) return;
        b.broken = `the audio worklet was not loaded: ${e.message}`;
        if (b.blocked) EngAudio.event(b, EngAudio.Event.Unblocked); // a gesture would not help
        b.blocked = false;
        EngAudio.listen(b, false);
        b.out.close();
        b.out = null;
      });
      EngAudio.state(b);
      return '';
    },
    closeOutput(b) {
      const worklet = b.node?.worklet;
      b.node = null;
      if (worklet) {
        worklet.port.onmessage = null;
        worklet.port.postMessage(null);
        worklet.disconnect();
      }
    },
    serve(b) { // what the worklet asked for, also while it could not be given
      const { node } = b;
      if (!node?.owed || b.suspended) return;
      EngAudio.enter(() => !b.closed && !b.suspended && b.node === node && node.owed > 0, () => {
        const frames = node.owed;
        node.owed = 0;
        const from = _engAudioPump(b.self, frames) >>> 2;
        const samples = HEAPF32.slice(from, from + frames * node.channels);
        node.worklet.port.postMessage({ samples, frames }, [samples.buffer]);
      });
    },

    // -------------------------------------------------------------------------------------------- permission
    setPermission(b, permission) {
      if (b.permission !== permission) {
        b.permission = permission;
        EngAudio.event(b, EngAudio.Event.Permission);
      }
    },
    async watchPermission(b) {
      if (!globalThis.isSecureContext) return; // openCapture says why
      const { Permission } = EngAudio;
      b.permission = Permission.NotAsked; // until the answer: openCapture must not make the browser ask
      const read = () => {
        if (!b.closed) EngAudio.setPermission(b, { granted: Permission.Granted, denied: Permission.Denied }[b.status.state] ?? Permission.NotAsked);
      };
      try {
        b.status = await navigator.permissions.query({ name: 'microphone' });
        b.status.onchange = read;
        read();
      } catch { // this browser does not know the name: NotAsked until requestMicrophone, else openCapture would make it ask
      }
    },
    async request(b) {
      const { Permission } = EngAudio;
      try {
        if (globalThis.isSecureContext) {
          const stream = await navigator.mediaDevices.getUserMedia({ audio: true });
          for (const track of stream.getTracks()) track.stop(); // first of all
          b.permission = Permission.Granted;
          EngAudio.list(b); // it has names now
        }
      } catch (e) {
        if (e.name === 'NotAllowedError') b.permission = Permission.Denied;
        else if (b.permission === Permission.NotAsked) b.permission = Permission.Unknown; // openCapture says what is wrong
      }
      EngAudio.event(b, EngAudio.Event.Permission);
    },

    // ----------------------------------------------------------------------------------------------- capture
    steps: { echoCancellation: 'echo', noiseSuppression: 'noise', autoGainControl: 'gain' },
    // CaptureStarted with what the browser does to the signal now, as it says itself.
    started(b, capture) {
      const settings = capture.stream.getAudioTracks()[0].getSettings();
      const applied = Object.entries(EngAudio.steps).filter(([key]) => settings[key]).map(([, name]) => name).join(', ');
      EngAudio.event(b, EngAudio.Event.CaptureStarted, 0, applied && `browser: ${applied}`, () => b.capture === capture);
    },
    // Changes the open track, or, while it is being opened, what openCapture does at its end.
    async setProcessing(b, wanted) {
      const { capture } = b;
      if (!capture) return;
      capture.wanted = wanted;
      if (!capture.runs) return;
      try { // it takes the place of all constraints of getUserMedia
        await capture.stream.getAudioTracks()[0].applyConstraints({ ...capture.constraints, ...wanted });
      } catch { // refused: the settings are the old ones, and `started` tells them
      }
      if (b.capture === capture && capture.wanted === wanted) EngAudio.started(b, capture); // else the answer of the next one counts
    },
    async openCapture(b, channels, device, wanted) {
      EngAudio.closeCapture(b);
      const { Event, Failure, Permission } = EngAudio;
      const constraints = { deviceId: device ? { exact: device } : undefined, channelCount: channels };
      const capture = b.capture = { stream: null, context: null, runs: false, constraints, wanted };
      const mine = () => b.capture === capture;
      const end = (type, failure, text) => {
        if (!mine()) return;
        EngAudio.closeCapture(b);
        EngAudio.event(b, type, failure, text, () => !b.capture); // else it would reach the next one
      };
      if (!globalThis.isSecureContext) return end(Event.CaptureFailed, Failure.NotSecureContext);
      try {
        capture.stream = await navigator.mediaDevices.getUserMedia({ audio: { ...constraints, ...wanted } });
        if (!mine()) return EngAudio.release(capture); // closed meanwhile
        const [track] = capture.stream.getAudioTracks();
        track.onended = async () => { // the device is gone, or the user took the permission away
          const now = await navigator.permissions?.query({ name: 'microphone' }).catch(() => null);
          if (now?.state === 'denied') end(Event.CaptureFailed, Failure.PermissionDenied);
          else end(Event.CaptureStopped, Failure.DeviceLost);
        };
        const context = capture.context = new AudioContext(); // the browser's own rate; C++ converts
        await context.audioWorklet.addModule(EngAudio.workletUrl());
        if (!mine()) return;
        const worklet = new AudioWorkletNode(context, 'eng-audio-in',
          { numberOfInputs: 1, numberOfOutputs: 0, channelCount: channels, channelCountMode: 'explicit' });
        capture.source = context.createMediaStreamSource(capture.stream);
        capture.source.connect(worklet);
        worklet.port.onmessage = ({ data }) => EngAudio.enter(() => !b.closed && mine(), () => {
          const to = _engAudioFeedBuffer(b.self, data.length) >>> 2; // before HEAPF32 is read: it can grow the memory
          HEAPF32.set(data, to);
          _engAudioFeed(b.self, context.sampleRate);
        });
        capture.worklet = worklet;
        const started = context.resume();
        context.onstatechange = () => EngAudio.state(b);
        if (context.state !== 'running') EngAudio.listen(b, true); // it may wait for a gesture
        await started;
        if (!mine()) return;
        capture.runs = true;
        if (capture.wanted === wanted) EngAudio.started(b, capture);
        else EngAudio.setProcessing(b, capture.wanted);
        EngAudio.list(b);
      } catch (e) {
        const failure = { NotAllowedError: Failure.PermissionDenied, SecurityError: Failure.PermissionDenied, NotFoundError: Failure.NoDevice,
          OverconstrainedError: Failure.NoDevice, NotReadableError: Failure.DeviceBusy }[e.name] ?? Failure.Unsupported;
        if (failure === Failure.PermissionDenied && mine()) EngAudio.setPermission(b, Permission.Denied);
        end(Event.CaptureFailed, failure, `${e.name}: ${e.message}`);
      }
    },
    release(capture) {
      for (const track of capture.stream?.getTracks() ?? []) {
        track.onended = null;
        track.stop();
      }
      if (capture.worklet) capture.worklet.port.onmessage = null;
      if (capture.context) {
        capture.context.onstatechange = null;
        if (capture.context.state !== 'closed') capture.context.close();
      }
    },
    closeCapture(b) {
      const { capture } = b;
      b.capture = null;
      if (capture) EngAudio.release(capture);
    },

    // ----------------------------------------------------------------------------------------------- devices
    async list(b) {
      const devices = await navigator.mediaDevices?.enumerateDevices().catch(() => null);
      if (!devices || b.closed) return;
      const lines = devices.filter((d) => d.kind !== 'videoinput') // one line for each of kind, id, name
        .map((d) => `${d.kind === 'audioinput' ? 1 : 0}\n${d.deviceId}\n${d.label.replace(/[\r\n]/g, ' ')}\n`).join('');
      if (lines !== b.devices) {
        b.devices = lines;
        EngAudio.event(b, EngAudio.Event.ListChanged);
      }
    },
  },

  // ----------------------------------------------------------------------------------------------- what C++ calls
  engAudioWebCreate__deps: ['$EngAudio'],
  engAudioWebCreate__sig: 'vp',
  engAudioWebCreate: (self) => {
    const b = { self, closed: false, suspended: false, resuming: 0, blocked: false, listening: false, underruns: 0, devices: '',
      permission: EngAudio.Permission.Unknown };
    b.wake = () => EngAudio.wake(b);
    b.changed = () => EngAudio.list(b);
    EngAudio.backends.set(self, b);
    EngAudio.watchPermission(b);
    globalThis.navigator?.mediaDevices?.addEventListener('devicechange', b.changed);
    EngAudio.list(b);
  },
  engAudioWebDestroy__deps: ['$EngAudio'],
  engAudioWebDestroy__sig: 'vp',
  engAudioWebDestroy: (self) => {
    const b = EngAudio.backends.get(self);
    EngAudio.backends.delete(self);
    EngAudio.closeCapture(b);
    EngAudio.closeOutput(b);
    EngAudio.listen(b, false);
    b.closed = true;
    if (b.status) b.status.onchange = null;
    globalThis.navigator?.mediaDevices?.removeEventListener('devicechange', b.changed);
    b.out?.close();
  },
  engAudioWebOpenOutput__deps: ['$EngAudio'],
  engAudioWebOpenOutput__sig: 'ppiiip',
  engAudioWebOpenOutput: (self, rate, channels, target, device) => {
    const error = EngAudio.openOutput(EngAudio.backends.get(self), rate, channels, target, UTF8ToString(device));
    return error ? stringToNewUTF8(error) : 0; // C++ frees it
  },
  engAudioWebCloseOutput__deps: ['$EngAudio'],
  engAudioWebCloseOutput__sig: 'vp',
  engAudioWebCloseOutput: (self) => EngAudio.closeOutput(EngAudio.backends.get(self)),
  engAudioWebSuspend__deps: ['$EngAudio'],
  engAudioWebSuspend__sig: 'vp',
  engAudioWebSuspend: (self) => {
    const b = EngAudio.backends.get(self);
    b.suspended = true;
    b.out?.suspend();
  },
  engAudioWebResume__deps: ['$EngAudio'],
  engAudioWebResume__sig: 'vp',
  engAudioWebResume: (self) => {
    const b = EngAudio.backends.get(self);
    b.suspended = false;
    if (b.out) {
      ++b.resuming; // the "suspended" of a suspend() just before it can still come
      b.out.resume().catch(() => {}).then(() => { --b.resuming; EngAudio.state(b); });
    }
    EngAudio.serve(b);
  },
  engAudioWebUnderruns__deps: ['$EngAudio'],
  engAudioWebUnderruns__sig: 'dp',
  engAudioWebUnderruns: (self) => EngAudio.backends.get(self).underruns,
  engAudioWebDevices__deps: ['$EngAudio'],
  engAudioWebDevices__sig: 'pp',
  engAudioWebDevices: (self) => stringToNewUTF8(EngAudio.backends.get(self).devices), // C++ frees it
  engAudioWebPermission__deps: ['$EngAudio'],
  engAudioWebPermission__sig: 'ip',
  engAudioWebPermission: (self) => EngAudio.backends.get(self).permission,
  engAudioWebRequest__deps: ['$EngAudio'],
  engAudioWebRequest__sig: 'vp',
  engAudioWebRequest: (self) => { EngAudio.request(EngAudio.backends.get(self)); },
  engAudioWebOpenCapture__deps: ['$EngAudio'],
  engAudioWebOpenCapture__sig: 'vpipiii',
  engAudioWebOpenCapture: (self, channels, device, echo, noise, gain) => {
    EngAudio.openCapture(EngAudio.backends.get(self), channels, UTF8ToString(device),
      { echoCancellation: !!echo, noiseSuppression: !!noise, autoGainControl: !!gain });
  },
  engAudioWebSetProcessing__deps: ['$EngAudio'],
  engAudioWebSetProcessing__sig: 'vpiii',
  engAudioWebSetProcessing: (self, echo, noise, gain) => {
    EngAudio.setProcessing(EngAudio.backends.get(self), { echoCancellation: !!echo, noiseSuppression: !!noise, autoGainControl: !!gain });
  },
  engAudioWebCloseCapture__deps: ['$EngAudio'],
  engAudioWebCloseCapture__sig: 'vp',
  engAudioWebCloseCapture: (self) => EngAudio.closeCapture(EngAudio.backends.get(self)),

  $EngAudioWorklet: JSON.stringify(String.raw`
#include "audio_worklet.js"
`),
});
