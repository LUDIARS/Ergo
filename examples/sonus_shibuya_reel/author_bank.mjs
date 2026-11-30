import { mkdirSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';
import { run } from './process.mjs';

const rate = 48000;
const states = ['Day', 'Dusk', 'Rain', 'Night'];
const notes = [
  [0, 7, 11, 14, 7, 9, 4, 7], [-3, 4, 7, 11, 4, 7, 2, 4],
  [-5, 2, 7, 10, 2, 5, 0, 2], [-7, 0, 3, 7, 0, 3, -2, 0],
];

function audio(path, seconds, signal) {
  const count = Math.round(seconds * rate);
  const wav = Buffer.alloc(44 + 2 * count);
  wav.write('RIFF'); wav.writeUInt32LE(wav.length - 8, 4);
  wav.write('WAVEfmt ', 8); wav.writeUInt32LE(16, 16);
  wav.writeUInt16LE(1, 20); wav.writeUInt16LE(1, 22);
  wav.writeUInt32LE(rate, 24); wav.writeUInt32LE(2 * rate, 28);
  wav.writeUInt16LE(2, 32); wav.writeUInt16LE(16, 34);
  wav.write('data', 36); wav.writeUInt32LE(2 * count, 40);
  for (let i = 0; i < count; ++i) {
    wav.writeInt16LE(Math.round(32767 * signal(i / rate, i)), 44 + 2 * i);
  }
  writeFileSync(path, wav, { flag: 'wx' });
}

const cycle = x => Math.sin(2 * Math.PI * x);
function passage(part, time) {
  const note = Math.floor(time * 4);
  const local = time - note * .25;
  const pitch = 261.625565 * 2 ** (notes[part][note] / 12);
  const bass = 65.406391 * 2 ** (notes[part][0] / 12);
  const envelope = (1 - Math.exp(-85 * local)) * Math.exp(-(9 + 2 * part) * local);
  const ends = Math.min(1, 60 * time, 60 * (2 - time));
  return ends * (.095 * envelope * (cycle(pitch * local) + .35 * cycle(2 * pitch * local)) +
    .055 * cycle(time * bass) * (.55 + .45 * cycle(time)));
}

function step(surface, t, i) {
  const rough = ((Math.imul((i ^ (i >>> 7)) + surface * 67, 0x27d4eb2d) >>> 16) / 32768) - 1;
  const attack = Math.min(1, t * 500);
  return attack * Math.exp(-t * (surface === 2 ? 27 : 46)) *
    (.12 * cycle(t * (surface === 1 ? 154 : 79)) + (surface === 2 ? .32 : .17) * rough);
}

export async function authorBank(directory, sonusBuild) {
  const project = join(directory, 'sonus-project');
  const banks = join(directory, 'banks');
  mkdirSync(project);
  const bank = 'Shibuya';
  let sequence = 0;
  function add(type, name, fields = {}) {
    const id = String(++sequence).padStart(12, '0');
    const guid = 'd996ea19-7a25-463d-9c97-' + id;
    writeFileSync(join(project, id + '.json'), JSON.stringify({ type, guid, name, ...fields }));
  }
  add('bank', bank);
  add('bus', 'ReelMaster', { bank, master: true, channels: 2 });
  for (const bus of ['ReelAmbience', 'ReelEffects', 'ReelMusic']) {
    add('bus', bus, { bank, parent: 'ReelMaster' });
  }
  states.forEach((name, index) => {
    const file = name + '.wav';
    audio(join(project, file), 2, time => passage(index, time));
    add('asset', name, { bank, file });
    add('segment', 'Segment' + name, { asset: name, bars: 1 });
    add('playlist', 'Playlist' + name, { loopCount: 0, entries: [{ segment: 'Segment' + name }] });
  });
  for (const initialState of states) {
    add('event', 'Music' + initialState, { bank, bus: 'ReelMusic', music: {
      initialState,
      states: states.map(name => ({ name, playlist: 'Playlist' + name })),
      transitions: [{ from: '*', to: '*', timing: 'nextBar', fadeOutBeats: .0625, fadeInBeats: .0625 }],
    } });
  }
  const materials = ['asphalt', 'tile', 'wet'];
  const footsteps = {};
  materials.forEach((name, index) => {
    const file = name + '.wav';
    audio(join(project, file), .25, (t, i) => step(index, t, i));
    add('asset', name, { bank, file });
    const event = 'Step' + name;
    add('event', event, { bank, bus: 'ReelAmbience', is3D: true, maxDistance: 23, tracks: [{
      clips: [{ asset: name }],
    }] });
    footsteps[name] = event;
  });
  add('materialTable', 'ReelSurfaces', { bank, materials, footsteps });
  add('event', 'ReelPassingVehicle', { bank, bus: 'ReelEffects', is3D: true, maxDistance: 75,
    tracks: [{ clips: [{ asset: 'asphalt' }] }] });
  await run(sonusBuild, ['--project', project, '--out', banks, '--release', '--quiet', '--werror'],
    { cwd: directory });
  return join(banks, bank + '.sndb');
}
