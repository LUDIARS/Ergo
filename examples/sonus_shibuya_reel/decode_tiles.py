"""Transcode checked GLBs using Blender's bundled glTF/Draco codec."""
from pathlib import Path
import sys

import bpy


def decode(directory, count):
    for index in range(count):
        source = directory / f"packed-tile-{index}.glb"
        target = directory / f"tile-{index}.glb"
        bpy.ops.wm.read_factory_settings(use_empty=True)
        if bpy.ops.import_scene.gltf(filepath=str(source)) != {"FINISHED"}:
            raise RuntimeError(f"Cannot decode tile {index}")
        if not any(obj.type == "MESH" and obj.data.polygons for obj in bpy.context.scene.objects):
            raise RuntimeError(f"Tile {index} has no triangles")
        result = bpy.ops.export_scene.gltf(
            filepath=str(target), export_format="GLB", export_materials="EXPORT",
            export_animations=False, export_texcoords=True, export_yup=True,
        )
        if result != {"FINISHED"}:
            raise RuntimeError(f"Cannot export tile {index}")
        source.unlink()


if __name__ == "__main__":
    root, total = sys.argv[sys.argv.index("--") + 1:]
    decode(Path(root), int(total))
