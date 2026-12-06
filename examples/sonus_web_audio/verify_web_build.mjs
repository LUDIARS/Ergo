// Checks the Emscripten build of examples/sonus_web_audio (spec/module/audio_sonus.md,
// "ブラウザ (Emscripten)"): the page, its JS and its wasm exist, the wasm is a valid
// module with imported (shared) memory, and the JS carries Sonus' Web Audio output path
// (AudioWorkletNode + audioWorklet.addModule over SharedArrayBuffer) and a pthread pool
// for Sonus' threads. It does not play sound: that needs a browser, a cross-origin
// isolated page and a person's gesture.
//
//   node examples/sonus_web_audio/verify_web_build.mjs <build-dir>/examples/sonus_web_audio
import assert from 'node:assert/strict';
import { existsSync, readFileSync } from 'node:fs';
import { join, resolve } from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';
import { contract } from '../../contracts/contract-runtime.mjs';
import augurContract_1d96db63 from './contracts/verifyWebAudioBuild.mjs'; /* augur-inject:contract-predicate:38b0140e */ /* augur-inject:import:127fcb38 */

const NAME = 'ergo_example_sonus_web_audio';
// Sonus' default threads: audio + 2 realtime + 2 normal workers + IO.
const SONUS_THREADS = 6;

function read(directory, extension) {
  const file = join(directory, `${NAME}.${extension}`);
  assert.ok(existsSync(file), `missing ${file}`);
  return readFileSync(file);
}

export async function verifyWebAudioBuild(options) {
  const directory = resolve(options.directory);
  const html = read(directory, 'html').toString('utf8');
  const js = read(directory, 'js').toString('utf8');
  const wasm = read(directory, 'wasm');

  assert.ok(html.includes(`${NAME}.js`), 'the page does not load the example script');

  const module = await WebAssembly.compile(wasm);
  const memory = WebAssembly.Module.imports(module).find(entry => entry.kind === 'memory');
  assert.ok(memory, 'the wasm does not import its memory (a -pthread build shares an imported memory)');

  for (const marker of ['AudioWorkletNode', 'audioWorklet.addModule', 'SharedArrayBuffer']) {
    assert.ok(js.includes(marker), `the JS lacks ${marker} (Sonus' Web Audio output is not linked)`);
  }
  const pool = /pthreadPoolSize\s*=\s*(\d+)/.exec(js);
  assert.ok(pool, 'the JS has no pthread pool (-sPTHREAD_POOL_SIZE)');
  assert.ok(Number(pool[1]) >= SONUS_THREADS,
    `pthread pool ${pool[1]} is smaller than Sonus' ${SONUS_THREADS} threads`);
  return true;
}
// @ts-expect-error augur-inject
verifyWebAudioBuild = contract(verifyWebAudioBuild, { ...augurContract_1d96db63, contractId: 'C-22', mode: 'observe', sample: 1, where: 'examples/sonus_web_audio/verify_web_build.mjs:25', rule: 'contract-wrap', id: '1d96db63' }); /* augur-inject:contract-wrap:1d96db63 */

if (process.argv[1] && import.meta.url === pathToFileURL(resolve(process.argv[1])).href) {
  const directory = process.argv[2];
  if (!directory) {
    console.error(`usage: node ${fileURLToPath(import.meta.url)} <build-dir>/examples/sonus_web_audio`);
    process.exit(2);
  }
  await verifyWebAudioBuild({ directory });
  console.log('sonus_web_audio build: ok');
}
