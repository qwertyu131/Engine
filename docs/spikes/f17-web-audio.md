# Spike: Web Audio in Firefox (plan F17 Task 13, Step 0)

2026-12-29, Firefox 162.0.2 (installed, throw-away profile, headless with the GPU process), Windows 11, Emscripten 7.0.5 with JSPI.
Program: `tests/web/audio/probe.mjs` and `probe.cpp`; the command is in `probe.mjs`. No page had the speakers, and the microphone was
the fake one of Firefox. The numbers of (b) were taken under the bench lock on a quiet machine (start 04:23:42, 39 s).

| Question | Answer | For the backend |
|---|---|---|
| (a) An export that is not in `JSPI_EXPORTS`, called while another export is suspended for 200 ms | 48 calls, 0 wrong results, the suspended call returned right, a call after it too | It works. The rule "note the request, serve it right after the call" stays until F10 allows more |
| (b) `postMessage` queue, a page with 60 frames per second (4 ms of work each) that blocks for 50 ms once per second, 10 s each | 60 ms: 0 gaps, lowest fill 4 ms. 100 ms: 0 gaps, lowest 44 ms. 200 ms: 0 gaps, lowest 144 ms | 100 ms. With 60 ms there is no reserve |
| (c) Microphone without hardware: `media.navigator.streams.fake` | Works: a tone of 1000 Hz (measured: 1002, bins of 3 Hz), 48 kHz, one channel, `permissions.query` says "granted" | The capture tests are automatic, not manual |
| (c) Refusal: `permissions.default.microphone` = 2 | `getUserMedia` ends with `NotAllowedError`, `permissions.query` says "denied"; it can be changed while the browser runs | As above |

On a machine at full load, with other builds beside it, (b) had gaps in every run with 60 ms, 32 to 122 gaps with 100 ms and 0 to 7
with 200 ms; single frames took up to 5.3 s. That says nothing about a normal machine, but `au.BufferMs` can raise the queue.

Also seen, and used:

- A new `AudioContext` is suspended, and `resume()` without a gesture leaves it so. After a click it still is suspended; `resume()`
  then works.
- Puppeteer's `page.evaluate` counts as a gesture. The tests evaluate through WebDriver BiDi with `userActivation: false`.
- `AudioContext.setSinkId` does not exist in Firefox 162.
- Before the first permitted `getUserMedia` the list has kinds only: ids and names are empty, and no output is in it.
- An `http` page on another name than localhost has `isSecureContext` false, no `navigator.mediaDevices` and no `audioWorklet`.
- `media.audio_loopback_dev` with a name that does not exist hides every microphone, the fake one too, and Firefox now and then still
  finds none for some seconds after the preference was cleared. So the tests do not use it.
- `media.cubeb.force_null_context` takes all audio hardware away, but then no `AudioContext` ever runs.
- The program needs `-sSTACK_SIZE=1MB`: with the default of 64 KB the probe wrote over its stack.

The real microphone was not opened: Windows keeps the time of the last use for each program, and that of Firefox did not change.
