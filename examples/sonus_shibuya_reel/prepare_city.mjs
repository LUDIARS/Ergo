import { createHash } from 'node:crypto';
import { readFileSync, lstatSync, realpathSync, writeFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { join, relative, isAbsolute, sep } from 'node:path';
import { run } from './process.mjs';

function readBounded(root, name, maximum) {
  const path = realpathSync(join(root, name));
  const location = relative(root, path);
  const stat = lstatSync(path);
  if (isAbsolute(location) || location === '..' || location.startsWith('..' + sep) ||
      !stat.isFile() || stat.size > maximum) {
    throw new Error('Invalid file: ' + name);
  }
  const data = readFileSync(path);
  if (data.length !== stat.size) throw new Error('File changed: ' + name);
  return data;
}

function buildingPhoto(json, binary) {
  if (!json.images?.length) return undefined;
  const fail = () => { throw new Error('Unsupported building photo layout'); };
  if (json.images.length !== 1 || json.textures?.length !== 1) fail();
  const texture = json.textures[0];
  const image = json.images[0];
  const view = json.bufferViews?.[image.bufferView];
  const offset = view?.byteOffset ?? 0;
  if (texture.extensions?.EXT_texture_webp?.source !== 0 || image.mimeType !== 'image/webp' ||
      view?.buffer !== 0 || !Number.isSafeInteger(offset) || offset < 0 ||
      !Number.isSafeInteger(view.byteLength) || view.byteLength < 12 ||
      offset + view.byteLength > binary.length) fail();
  return binary.subarray(offset, offset + view.byteLength);
}

function checkedGlb(tile, preservePhotos) {
  if (tile.length < 48 || tile.toString('ascii', 0, 4) !== 'b3dm' ||
      tile.readUInt32LE(4) !== 1 || tile.readUInt32LE(8) !== tile.length) {
    throw new Error('Invalid b3dm header');
  }
  const offset = 28 + [12, 16, 20, 24].reduce((sum, i) => sum + tile.readUInt32LE(i), 0);
  if (offset > tile.length - 20 || tile.toString('ascii', offset, offset + 4) !== 'glTF' ||
      tile.readUInt32LE(offset + 4) !== 2 || tile.readUInt32LE(offset + 8) !== tile.length - offset ||
      tile.readUInt32LE(offset + 16) !== 0x4e4f534a ||
      tile.readUInt32LE(offset + 12) > tile.length - offset - 20) {
    throw new Error('Invalid embedded GLB');
  }
  const json = JSON.parse(tile.subarray(offset + 20, offset + 20 + tile.readUInt32LE(offset + 12)));
  const center = json.extensions?.CESIUM_RTC?.center;
  if (!Array.isArray(center) || center.length !== 3 ||
      !center.every(value => Number.isFinite(value) && Math.abs(value) < 1e7)) {
    throw new Error('Missing or invalid CESIUM_RTC center');
  }
  if ([...(json.buffers ?? []), ...(json.images ?? [])].some(item => item.uri != null)) {
    throw new Error('Expected a self-contained GLB');
  }
  const packed = tile.subarray(offset);
  const binaryOffset = 20 + packed.readUInt32LE(12);
  if (binaryOffset + 8 > packed.length || packed.readUInt32LE(binaryOffset + 4) !== 0x004e4942 ||
      packed.readUInt32LE(binaryOffset) !== packed.length - binaryOffset - 8 ||
      json.buffers?.length !== 1 || !Array.isArray(json.accessors)) {
    throw new Error('Expected a single GLB binary chunk');
  }
  let elements = 0;
  for (const accessor of json.accessors) {
    if (!Number.isSafeInteger(accessor.count) || accessor.count < 1 ||
        (elements += accessor.count) > 2000000 || accessor.sparse) {
      throw new Error('GLB accessor budget exceeded');
    }
  }
  const draco = 'KHR_draco_mesh_compression';
  const photo = preservePhotos ? buildingPhoto(json, packed.subarray(binaryOffset + 8)) : undefined;
  for (const mesh of json.meshes ?? []) {
    for (const primitive of mesh.primitives) {
      const texture = json.materials?.[primitive.material]?.pbrMetallicRoughness?.baseColorTexture;
      const uv = primitive.attributes?.TEXCOORD_0 ?? primitive.extensions?.[draco]?.attributes?.TEXCOORD_0;
      if (photo && texture && (texture.index !== 0 || (texture.texCoord ?? 0) !== 0 || uv == null)) {
        throw new Error('Unsupported building photo coordinates');
      }
      primitive.material = photo && texture ? 1 : 0;
      if (primitive.extensions) primitive.extensions = { [draco]: primitive.extensions[draco] };
    }
  }
  for (const key of ['extensions', 'materials', 'textures', 'images', 'samplers']) delete json[key];
  json.materials = [{ name: 'ReelPlain' }, { name: 'ReelPhoto' }];
  for (const key of ['extensionsUsed', 'extensionsRequired']) {
    json[key] = (json[key] ?? []).filter(ext => ext === draco);
  }
  const text = Buffer.from(JSON.stringify(json));
  const padded = Math.ceil(text.length / 4) * 4;
  const glb = Buffer.alloc(20 + padded, 0x20);
  packed.copy(glb, 0, 0, 20);
  glb.writeUInt32LE(glb.length + packed.length - binaryOffset, 8);
  glb.writeUInt32LE(padded, 12);
  text.copy(glb, 20);
  return { glb: Buffer.concat([glb, packed.subarray(binaryOffset)]), center, photo };
}

export function verifiedTiles(directory, includeTileset) {
  const root = realpathSync(directory);
  const maxTileSize = 64 * 1024 * 1024;
  const manifest = JSON.parse(readBounded(root, 'manifest.json', 4 * 1024 * 1024));
  if (!Array.isArray(manifest.files) || !manifest.files.length || manifest.files.length > 256) {
    throw new Error('Unexpected manifest file count');
  }
  const entries = new Map();
  let total = 0;
  for (const entry of manifest.files) {
    if (!/^data\/data\d+\.b3dm$/.test(entry.path) || entries.has(entry.path) ||
        !/^[a-f0-9]{64}$/.test(entry.sha256) ||
        !Number.isSafeInteger(entry.bytes) || entry.bytes < 48 || entry.bytes > maxTileSize) {
      throw new Error('Invalid manifest tile entry');
    }
    entries.set(entry.path, entry);
    total += entry.bytes;
    if (total > 256 * 1024 * 1024) throw new Error('Manifest exceeds input budget');
  }
  if (includeTileset) {
    const tileset = JSON.parse(readBounded(root, 'tileset.json', 4 * 1024 * 1024));
    const children = tileset.root?.children;
    if (tileset.root?.transform || !Array.isArray(children) || children.length !== entries.size ||
        new Set(children.map(child => child.content?.uri)).size !== entries.size ||
        children.some(child => child.transform || child.children || !entries.has(child.content?.uri))) {
      throw new Error('Tileset and manifest disagree or use an unsupported layout');
    }
  }
  return [...entries.values()].map(entry => {
    const tile = readBounded(root, entry.path, entry.bytes);
    if (tile.length !== entry.bytes || createHash('sha256').update(tile).digest('hex') !== entry.sha256) {
      throw new Error('SHA-256 mismatch: ' + entry.path);
    }
    return checkedGlb(tile, includeTileset);
  });
}

export async function prepareCity(input, output, blender, ffmpeg) {
  const city = [verifiedTiles(input, true), verifiedTiles(join(input, 'roads'), false)];
  const rows = [];
  for (const [group, tiles] of city.entries()) {
    for (const { glb, center, photo } of tiles) {
      const name = 'tile-' + rows.length + '.glb';
      writeFileSync(join(output, 'packed-' + name), glb, { flag: 'wx' });
      if (photo) {
        const stem = 'photo-' + rows.length;
        writeFileSync(join(output, stem + '.webp'), photo, { flag: 'wx' });
        await run(ffmpeg, ['-nostdin', '-v', 'error', '-max_pixels', '67108864', '-i', stem + '.webp',
          '-frames:v', '1', '-vf', 'scale=1024:1024:flags=lanczos', '-pix_fmt', 'rgba',
          '-f', 'rawvideo', stem + '.rgba'], { cwd: output });
      }
      rows.push([group, name, ...center, Number(Boolean(photo))].join(' '));
    }
  }
  const list = join(output, 'city.list');
  writeFileSync(list, rows.join('\n') + '\n', { flag: 'wx' });
  await run(blender, ['--background', '--factory-startup', '--disable-autoexec',
    '--python-exit-code', '1', '--python', fileURLToPath(new URL('./decode_tiles.py', import.meta.url)),
    '--', output, String(rows.length)], { cwd: output });
  return list;
}
