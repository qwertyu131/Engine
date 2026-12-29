// The page for the manual check M9 of docs/audio.md: node tests/web/audio/serve.mjs, then open the address in a browser. Here the
// sound is real, and so is the microphone after you have allowed it. Ctrl+C ends it.
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { answerFile, serve } from '../../../tools/webtest/launch.mjs';

const here = path.dirname(fileURLToPath(import.meta.url));
const module = process.env.ENG_AUDIO_PAGE ?? path.join(here, '../../../build/web-webgpu/tests/web/audio');
const server = await serve(here, { '/module/': (req, name) => answerFile(module, name) });
console.log(`${server.url}/page.html`);
