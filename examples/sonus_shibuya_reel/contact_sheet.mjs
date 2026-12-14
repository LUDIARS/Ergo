import { run } from './process.mjs';

export async function writeContactSheet(ffmpeg, cwd, video, output, fps, cues) {
  if (cues.length !== 6 || cues.some(cue => !Number.isSafeInteger(cue) || cue < 0)) {
    throw new Error('Expected six capture cue times');
  }
  const selected = cues.map(cue => 'eq(n\\,' + (cue + 8) * fps + ')').join('+');
  await run(ffmpeg, ['-nostdin', '-v', 'error', '-i', video, '-an', '-vf',
    'select=' + selected + ',scale=640:360:flags=lanczos,tile=3x2',
    '-frames:v', '1', '-threads', '1', '-update', '1', output], { cwd });
}
