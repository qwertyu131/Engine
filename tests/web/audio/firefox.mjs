// The Firefox of the audio tests (plan F17 Task 13): no sound, and no real microphone, also when a test is wrong.
//
//   sound       a page that asks for the speakers (AudioContext.destination) gets an exception; the volume of the browser is 0
//   microphone  At the start the permission is "deny", and the page refuses getUserMedia. useFakeMicrophone() reads
//               media.navigator.streams.fake back from the running browser, and only setMicrophone() after it, which reads it again,
//               changes the permission. (media.audio_loopback_dev with a name that does not exist is no guard for these tests: for
//               some time after it was cleared Firefox 162 now and then finds no microphone, not even the fake one.)
//
// A missing Firefox is an error, never a skip.
import { closeFirefox, launchFirefox, MODES, serve } from '../../../tools/webtest/launch.mjs';

const MICROPHONE = 'permissions.default.microphone', FAKE = 'media.navigator.streams.fake';
const PERMISSIONS = { ask: 0, allow: 1, deny: 2 }; // nsIPermissionManager
const PREFS = {
  [MICROPHONE]: PERMISSIONS.deny,
  [FAKE]: true,
  'media.volume_scale': '0.0',
  'network.dns.localDomains': 'audio-test.example', // an http page that is not a secure context
  'dom.security.https_first': false,
};

// In every page before its own scripts. micCalls counts getUserMedia, micTracks holds what it gave.
function guard(microphone) {
  Object.defineProperty(BaseAudioContext.prototype, 'destination', {
    get() { throw new Error('test page: the speakers were asked for'); } });
  globalThis.micCalls = 0;
  globalThis.micTracks = [];
  if (!navigator.mediaDevices) return;
  const real = navigator.mediaDevices.getUserMedia.bind(navigator.mediaDevices);
  navigator.mediaDevices.getUserMedia = async (constraints) => {
    ++micCalls;
    if (!microphone) throw new DOMException('test page: no microphone here', 'NotAllowedError');
    const stream = await real(constraints);
    micTracks.push(...stream.getTracks());
    return stream;
  };
}

export class AudioFirefox {
  #fake = false;

  static async start() {
    const f = new AudioFirefox();
    Object.assign(f, await launchFirefox({ mode: MODES[0], prefs: PREFS, env: { MOZ_REMOTE_ALLOW_SYSTEM_ACCESS: '1' } }));
    return f;
  }
  close() { return closeFirefox(this.browser); }

  // microphone: getUserMedia goes on to the browser, whose permission decides.
  async page(url, { microphone = false } = {}) {
    if (microphone && !this.#fake) throw new Error('call useFakeMicrophone() first');
    const page = await this.browser.newPage();
    await page.evaluateOnNewDocument(guard, microphone);
    await page.goto(url, { waitUntil: 'load' });
    return page;
  }

  // page.evaluate() of Puppeteer counts as a gesture of the user, which ends the autoplay rule of the page. This one does not.
  // The result goes through JSON.
  async run(page, f, ...args) {
    const expression = `(async () => JSON.stringify(await (${f})(...${JSON.stringify(args)})))()`;
    const text = await this.#evaluate({ expression, target: { context: page.mainFrame()._id }, awaitPromise: true });
    return text === undefined ? undefined : JSON.parse(text);
  }

  async useFakeMicrophone() {
    if (await this.#pref(FAKE) !== true) throw new Error(`${FAKE} is off in the running browser`);
    this.#fake = true;
  }
  async setMicrophone(permission) { // 'ask' | 'allow' | 'deny'
    if (!this.#fake || await this.#pref(FAKE) !== true) throw new Error('call useFakeMicrophone() first');
    await this.#chrome(`Services.prefs.setIntPref('${MICROPHONE}', ${PERMISSIONS[permission]})`);
  }

  #pref(name) { return this.#chrome(`Services.prefs.getBoolPref('${name}', false)`); }
  // JavaScript with the rights of the browser itself (WebDriver BiDi, MOZ_REMOTE_ALLOW_SYSTEM_ACCESS).
  async #chrome(expression) {
    const tree = await this.browser.connection.send('browsingContext.getTree', { 'moz:scope': 'chrome' });
    return this.#evaluate({ expression, target: { context: tree.result.contexts[0].context }, awaitPromise: false });
  }
  async #evaluate(command) {
    const { result } = await this.browser.connection.send('script.evaluate', { ...command, userActivation: false });
    if (result.type !== 'success') throw new Error(`in the page: ${result.exceptionDetails.text}`);
    return result.result.value;
  }
}

export { serve };
