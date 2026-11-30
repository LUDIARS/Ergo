import { contract } from '../../contracts/contract-runtime.mjs'; /* augur-inject:import:fdfccbb6 */
import augurContract_bbeb1b9b from './contracts/verifyReelAudio.mjs'; /* augur-inject:contract-predicate:d52865d2 */
import augurContract_096683fc from './contracts/verifyReelCity.mjs'; /* augur-inject:contract-predicate:e99a0742 */
import augurContract_bc80b728 from './contracts/verifyReelVideo.mjs'; /* augur-inject:contract-predicate:b0b994ca */
import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, resolve } from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';
import { verifiedTiles } from './prepare_city.mjs';
import { authorBank } from './author_bank.mjs';
import { run } from './process.mjs';

async function scratch(callback) {
  const directory = mkdtempSync(join(tmpdir(), 'ergo-shibuya-test-'));
  try {
    return await callback(directory);
  } finally {
    rmSync(directory, { recursive: true, force: true });
  }
}

function expectPcm(file, samples) {
  const wav = readFileSync(file);
  assert.equal(wav.toString('ascii', 0, 4), 'RIFF');
  assert.equal(wav.toString('ascii', 8, 16), 'WAVEfmt ');
  assert.equal(wav.readUInt16LE(20), 1);
  assert.equal(wav.readUInt16LE(22), 2);
  assert.equal(wav.readUInt32LE(24), 48000);
  assert.equal(wav.readUInt16LE(34), 16);
  assert.equal(wav.toString('ascii', 36, 40), 'data');
  assert.equal(wav.readUInt32LE(40), samples * 4);
  assert.equal(wav.length, 44 + samples * 4);
  for (let second = 0; second < samples; second += 48000) {
    const begin = 44 + second * 4;
    assert.ok(wav.subarray(begin, begin + 48000 * 4).some(value => value !== 0));
  }
  return wav;
}

export async function verifyReelAudio(options) {
  const executable = resolve(options.executable);
  return scratch(async directory => {
    const bank = await authorBank(directory, resolve(options.sonusBuild));
    const cues = await run(executable, ['--cues'], { capture: true });
    assert.deepEqual(cues.trim().split(/\s+/).map(Number), [0, 24, 48, 72, 96, 120]);
    const args = ['29', String(95 * 29), String(3 * 29), bank];
    const recording = await run(executable, ['first.wav', ...args], { cwd: directory, capture: true });
    assert.match(recording, /^Music Rain at sample 4608000$/m);
    await run(executable, ['second.wav', ...args], { cwd: directory });
    const first = expectPcm(join(directory, 'first.wav'), 144000);
    const second = expectPcm(join(directory, 'second.wav'), 144000);
    const digest = wav => createHash('sha256').update(wav).digest('hex');
    assert.equal(digest(first), digest(second), 'Two captures from the same scene and arguments differed');
    return true;
  });
}
// @ts-expect-error augur-inject
verifyReelAudio = contract(verifyReelAudio, { ...augurContract_bbeb1b9b, contractId: 'C-18', mode: 'observe', sample: 1, where: 'examples/sonus_shibuya_reel/verify_reel.mjs:1', rule: 'contract-wrap', id: 'bbeb1b9b' }); /* augur-inject:contract-wrap:bbeb1b9b */

export async function verifyReelCity(options) {
  return scratch(directory => {
    const path = 'data/data1.b3dm';
    mkdirSync(join(directory, 'data'));
    const json = Buffer.from(JSON.stringify({ asset: { version: '2.0' },
      extensions: { CESIUM_RTC: { center: [1, 2, 3] } }, buffers: [{ byteLength: 4 }],
      accessors: [{ count: 1 }] }));
    const padded = Math.ceil(json.length / 4) * 4;
    const tile = Buffer.alloc(28 + 20 + padded + 12, 0);
    tile.write('b3dm');
    tile.writeUInt32LE(1, 4);
    tile.writeUInt32LE(tile.length, 8);
    tile.write('glTF', 28);
    tile.writeUInt32LE(2, 32);
    tile.writeUInt32LE(tile.length - 28, 36);
    tile.writeUInt32LE(padded, 40);
    tile.write('JSON', 44);
    tile.fill(0x20, 48, 48 + padded);
    json.copy(tile, 48);
    tile.writeUInt32LE(4, 48 + padded);
    tile.write('BIN\0', 52 + padded);
    const sha256 = createHash('sha256').update(tile).digest('hex');
    writeFileSync(join(directory, 'tileset.json'), JSON.stringify({ root: { children: [{ content: { uri: path } }] } }));
    writeFileSync(join(directory, 'manifest.json'), JSON.stringify({ files: [{ path, bytes: tile.length, sha256 }] }));
    writeFileSync(join(directory, path), tile);
    assert.deepEqual(verifiedTiles(directory, true)[0].center, [1, 2, 3]);
    tile[tile.length - 1] ^= 1;
    writeFileSync(join(directory, path), tile);
    assert.throws(() => verifiedTiles(directory, true), /SHA-256 mismatch/);
    return true;
  });
}
// @ts-expect-error augur-inject
verifyReelCity = contract(verifyReelCity, { ...augurContract_096683fc, contractId: 'C-19', mode: 'observe', sample: 1, where: 'examples/sonus_shibuya_reel/verify_reel.mjs:5', rule: 'contract-wrap', id: '096683fc' }); /* augur-inject:contract-wrap:096683fc */

export async function verifyReelVideo(options) {
  const record = fileURLToPath(new URL('./record_reel.mjs', import.meta.url));
  const capture = await run(process.execPath, [record, ...options.captureArgs], { capture: true });
  assert.match(capture, /^SHaRC rendered [1-9]\d* frames$/m);
  const video = capture.trimEnd().split(/\r?\n/).at(-1);
  const probe = await run(options.ffprobe ?? 'ffprobe', ['-v', 'error', '-show_streams',
    '-of', 'json', video], { capture: true });
  const { streams } = JSON.parse(probe);
  const image = streams.find(stream => stream.codec_type === 'video');
  const audio = streams.find(stream => stream.codec_type === 'audio');
  assert.ok(image?.width && image?.height && Number(image.nb_frames) > 1);
  assert.equal(audio?.channels, 2);
  assert.ok(Math.abs(Number(image.duration) - Number(audio.duration)) < 0.1);
  process.stdout.write(video + '\n');
  return true;
}
// @ts-expect-error augur-inject
verifyReelVideo = contract(verifyReelVideo, { ...augurContract_bc80b728, contractId: 'C-20', mode: 'observe', sample: 1, where: 'examples/sonus_shibuya_reel/verify_reel.mjs:9', rule: 'contract-wrap', id: 'bc80b728' }); /* augur-inject:contract-wrap:bc80b728 */

if (process.argv[1] && import.meta.url === pathToFileURL(resolve(process.argv[1])).href) {
  const [, , mode, path, sonusBuild] = process.argv;
  const verify = { audio: verifyReelAudio, city: verifyReelCity, video: verifyReelVideo }[mode];
  if (!verify) throw new Error('Expected audio, city or video mode');
  await verify({ executable: path, sonusBuild, captureArgs: process.argv.slice(3) });
}
