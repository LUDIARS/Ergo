import { copyFileSync, mkdtempSync, realpathSync, statSync, statfsSync, rmSync, linkSync } from 'node:fs';
import { isAbsolute, join, relative, resolve, sep } from 'node:path';
import { fileURLToPath } from 'node:url';
import { parseArgs } from 'node:util';
import { prepareCity } from './prepare_city.mjs';
import { run } from './process.mjs';
import { authorBank } from './author_bank.mjs';
import { writeContactSheet } from './contact_sheet.mjs';

function outside(repo, path) {
  const location = relative(repo, path);
  if (isAbsolute(location) || location === '..' || location.startsWith('..' + sep)) return path;
  throw new Error('City data and generated files must live outside the repository');
}

function integer(input, min, max) {
  if (!/^\d+$/.test(input) || Number(input) < min || Number(input) > max) {
    throw new Error('Invalid numeric capture option: ' + input);
  }
  return Number(input);
}

async function main() {
  const { values } = parseArgs({ options: {
    city: { type: 'string' }, cache: { type: 'string' }, output: { type: 'string' },
    bin: { type: 'string' }, blender: { type: 'string' }, ffmpeg: { type: 'string', default: 'ffmpeg' },
    figmentum: { type: 'string' }, 'sonus-build': { type: 'string' },
    width: { type: 'string', default: '1920' }, height: { type: 'string', default: '1080' },
    fps: { type: 'string', default: '60' }, start: { type: 'string', default: '0' },
    frames: { type: 'string' }, sheet: { type: 'string' },
  } });
  for (const option of ['city', 'cache', 'output', 'bin', 'blender', 'figmentum', 'sonus-build']) {
    if (!values[option]) throw new Error('Missing --' + option);
  }
  const root = realpathSync(fileURLToPath(new URL('../../', import.meta.url)));
  const city = outside(root, realpathSync(values.city));
  const cache = outside(root, realpathSync(values.cache));
  const name = values.output;
  if (!/^[\w.-]+\.mp4$/i.test(name)) throw new Error('--output must be an MP4 filename in --cache');
  const bin = realpathSync(values.bin);
  const fps = integer(values.fps, 1, 120);
  const width = integer(values.width, 64, 1920);
  const height = integer(values.height, 64, 1080);
  if (width % 2 || height % 2) throw new Error('H.264 output requires even dimensions');
  const start = integer(values.start, 0, 144 * fps - 1);
  const frames = integer(values.frames ?? String(144 * fps - start), 1, 144 * fps - start);
  const final = join(cache, name);
  if (statSync(final, { throwIfNoEntry: false })) throw new Error('Output already exists: ' + final);
  const sheet = values.sheet;
  if (sheet && (!/^[\w.-]+\.png$/i.test(sheet) || start || frames !== 144 * fps)) {
    throw new Error('--sheet requires a PNG filename and a full reel');
  }
  if (sheet && statSync(join(cache, sheet), { throwIfNoEntry: false })) {
    throw new Error('Contact sheet already exists: ' + sheet);
  }
  const { bavail, bsize } = statfsSync(cache);
  if (bavail * bsize < width * height * frames * 3 + 512 * 1024 * 1024) {
    throw new Error('The cache volume has insufficient space for RGB frames and conversion');
  }
  const stage = mkdtempSync(join(cache, 'shibuya-'));
  try {
    const list = await prepareCity(city, stage, resolve(values.blender), values.ffmpeg);
    const timing = [fps, start, frames].map(String);
    const bank = await authorBank(stage, resolve(values['sonus-build']));
    await run(resolve(values.figmentum), ['gen-sound', 'impact', '--material', 'metal',
      '--material2', 'stone', '--size', '.21', '--speed', '1.7', '--seed', '65823',
      '--sr', '48000', '--wav', 'impact.wav'], { cwd: stage });
    await run(values.ffmpeg, ['-nostdin', '-v', 'error', '-i', 'impact.wav', '-ac', '1',
      '-ar', '48000', '-f', 's16le', 'impact.pcm'], { cwd: stage });
    await run(join(bin, 'ergo_example_shibuya_video.exe'),
      [list, 'frames.rgb', String(width), String(height), ...timing, 'sound-paths.txt'], { cwd: stage });
    const audio = join(bin, 'ergo_example_shibuya_audio.exe');
    await run(audio,
      ['audio.wav', ...timing, bank, 'impact.pcm', 'sound-paths.txt'], { cwd: stage });
    const args = ['-nostdin', '-v', 'error', '-f', 'rawvideo', '-pix_fmt', 'rgb24',
      '-video_size', width + 'x' + height, '-framerate', String(fps), '-i', 'frames.rgb', '-i', 'audio.wav'];
    if (start + frames === 144 * fps) {
      const end = (frames - 1) / fps;
      const begin = Math.max(0, end - 5);
      copyFileSync(join(process.env.WINDIR, 'Fonts', 'arial.ttf'), join(stage, 'credits.ttf'));
      args.push('-vf', 'drawtext=text=Source - MLIT Project PLATEAU Shibuya City 2025 (Buildings LOD2 / Roads LOD3)' +
        ':fontfile=credits.ttf:fontsize=h/36:fontcolor=white:box=1:boxcolor=black@0.7' +
        ':x=(w-tw)/2:y=h-th-h/14:enable=\'gte(t,' + begin + ')\'');
    }
    args.push('-c:v', 'libx264', '-preset', 'fast', '-pix_fmt', 'yuv420p', '-c:a', 'aac',
      '-b:a', '192k', '-movflags', '+faststart', 'reel.mp4');
    await run(values.ffmpeg, args, { cwd: stage });
    if (sheet) {
      const cues = await run(audio, ['--cues'], { cwd: stage, capture: true });
      await writeContactSheet(values.ffmpeg, stage, 'reel.mp4', 'scenes.png', fps,
        cues.trim().split(/\s+/).map(Number));
      linkSync(join(stage, 'scenes.png'), join(cache, sheet));
    }
    linkSync(join(stage, 'reel.mp4'), final);
    process.stdout.write(final + '\n');
  } finally {
    rmSync(stage, { recursive: true, force: true });
  }
}

main().catch(error => {
  process.stderr.write(error.message + '\n');
  process.exitCode = 1;
});
