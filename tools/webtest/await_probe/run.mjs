// Runs the waiting probe in the installed Firefox (plan F10 Task 11 Step 0). Start it through scripts/run_medium.py:
//
//   em++ -std=c++20 -O1 -fwasm-exceptions -sJSPI --use-port=<emdawnwebgpu_pkg>/emdawnwebgpu.port.py \
//        -sMODULARIZE -sEXPORT_ES6 -sINVOKE_RUN=0 -sEXIT_RUNTIME -sEXPORTED_RUNTIME_METHODS=callMain -sENVIRONMENT=web \
//        tools/webtest/await_probe/main.cpp -o build/f10/await/probe.mjs
//   python scripts/run_medium.py --timeout 120 -- node tools/webtest/await_probe/run.mjs build/f10/await [mode] [argument]
//
// Exit code: that of the program; 3 = the page or the module failed.
import { closeFirefox, launchFirefox, MODES, serve } from '../launch.mjs';

const [dir, mode = MODES[0], argument] = process.argv.slice(2);
const server = await serve(dir, { '/': () => ({ type: 'text/html; charset=utf-8', body: '<!doctype html><link rel="icon" href="data:,">' }) });
let firefox;
try {
  firefox = await launchFirefox({ mode });
  const page = await firefox.browser.newPage();
  await page.goto(`${server.url}/`, { waitUntil: 'load' });
  const r = await page.evaluate(async (args) => {
    const lines = [], errors = [];
    addEventListener('unhandledrejection', (e) => errors.push(String(e.reason)));
    addEventListener('error', (e) => errors.push(e.message));
    const adapter = await navigator.gpu?.requestAdapter();
    let code = null;
    try {
      const { default: create } = await import('/probe.mjs');
      const module = await create({ print: (s) => lines.push(s), printErr: (s) => lines.push(`stderr: ${s}`) });
      code = await module.callMain(args);
    } catch (e) {
      errors.push(`${e.name}: ${e.message}`);
    }
    return { code, lines, errors, fallback: adapter?.info.isFallbackAdapter };
  }, argument ? [argument] : []);
  console.log(`${firefox.version}, ${mode}, isFallbackAdapter ${r.fallback}`);
  for (const line of [...r.lines, ...r.errors.map((e) => `page error: ${e}`)]) console.log(line);
  console.log(`exit code of the program: ${r.code}`);
  process.exitCode = r.errors.length || r.code === null || r.fallback !== false ? 3 : r.code;
} finally {
  if (firefox) await closeFirefox(firefox.browser);
  await server.close();
}
