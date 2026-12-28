// Does WebGL2 in Firefox (ANGLE) compile and link every GLSL ES 3.00 program, and how long does it take? (plan F10 Task 6)
//
//   python scripts/run_medium.py --timeout 1800 --temp build/f10/tmp -- node tools/webtest/glsl_check.mjs \
//     --pack <dir>/glsl-es300.shaderpack [--mode auto|<mode of launch.mjs>] [--timeout <s>] [--firefox <exe>]
//
// Prints the info logs of a failed program, the time of each one (both compiles and the link, until the link status is
// there), the slowest ten and "<n> programs, <e> errors". The times depend on the load of the machine.
//
// Exit code: runCheck() of shader_check.mjs; a check that cannot see an error fails.
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { pairs, runCheck } from './shader_check.mjs';

const GLSL_ES300 = 4; // the target id in the pack
// Both stages compile; the fragment stage reads a varying that the vertex stage does not write.
const BROKEN = ['#version 300 es\nvoid main() { gl_Position = vec4(0.0); }',
  '#version 300 es\nprecision highp float;\nin vec4 missing;\nout vec4 color;\nvoid main() { color = missing; }'];

function openContext() {
  window.gl = document.createElement('canvas').getContext('webgl2', { antialias: false, powerPreference: 'high-performance' });
  if (!window.gl) throw new Error('no WebGL2 context');
}

function linkProgram(sources) {
  const { gl } = window;
  const errors = [];
  const begin = performance.now();
  const program = gl.createProgram();
  const shaders = sources.map((source, i) => {
    const s = gl.createShader(i ? gl.FRAGMENT_SHADER : gl.VERTEX_SHADER);
    gl.shaderSource(s, source);
    gl.compileShader(s);
    gl.attachShader(program, s);
    return s;
  });
  gl.linkProgram(program);
  const linked = gl.getProgramParameter(program, gl.LINK_STATUS);
  const ms = performance.now() - begin;
  shaders.forEach((s, i) => {
    if (!gl.getShaderParameter(s, gl.COMPILE_STATUS)) errors.push(`${i ? 'fragment' : 'vertex'} stage: ${gl.getShaderInfoLog(s)}`);
  });
  if (!linked) errors.push(`link: ${gl.getProgramInfoLog(program)}`);
  shaders.forEach((s) => gl.deleteShader(s));
  gl.deleteProgram(program);
  const e = gl.getError();
  if (e) errors.push(`GL error 0x${e.toString(16)}`);
  if (gl.isContextLost()) errors.push('context lost');
  return { ms, errors };
}

/** Prints the errors and the times, returns the number of programs with an error. */
export async function checkPrograms(call, programs, print = console.log) {
  await call(openContext);
  if (!(await call(linkProgram, BROKEN)).errors.length) throw new Error('Firefox reports no error for a broken program: nothing is checked');
  const times = [];
  let failed = 0;
  for (const { vs, fs } of programs) {
    const name = `${fs.shader}/${fs.key}/${vs.entry}+${fs.entry}`;
    const { ms, errors } = await call(linkProgram, [vs.source, fs.source]);
    for (const e of errors) print(`error ${name} ${e}`);
    print(`${ms.toFixed(0)} ms ${name}`);
    times.push({ ms, name });
    failed += errors.length > 0;
  }
  times.sort((a, b) => b.ms - a.ms);
  print(`link time ${times.reduce((sum, t) => sum + t.ms, 0).toFixed(0)} ms, slowest ten:`);
  for (const { ms, name } of times.slice(0, 10)) print(`  ${ms.toFixed(0)} ms ${name}`);
  print(`${programs.length} programs, ${failed} errors`);
  return failed;
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  process.exitCode = await runCheck({ argv: process.argv.slice(2), backend: 'webgl2', target: GLSL_ES300, prepare: pairs, check: checkPrograms });
}
