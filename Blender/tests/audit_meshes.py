"""Audit a folder of KFM files with the installed importer in background Blender.

Example: blender -b -P audit_meshes.py -- <monster-folder> <output.json>
"""
import json
from pathlib import Path
import sys
import traceback

import bpy
from io_scene_niftoolset import importer


def main():
    if not bpy.app.background:
        raise RuntimeError("Run this corpus test in a background Blender process.")
    source, output = map(Path, sys.argv[sys.argv.index("--")+1:])
    results = []
    for path in sorted(source.glob("*.kfm")):
        bpy.ops.wm.read_factory_settings(use_empty=True)
        try:
            asset = importer.load(bpy.context, path, "", "")
            rows = json.loads(bpy.data.texts[asset["nif_mesh_report"]].as_string())
            results.append(dict(model=path.stem, clips=len(asset["nif_clips"]),
                                actions=len(bpy.data.actions), meshes=rows))
        except Exception:
            results.append(dict(model=path.stem, error=traceback.format_exc()))
    output.write_text(json.dumps(results, indent=2), encoding="utf-8")
    errors = [r["model"] for r in results if "error" in r or r["clips"] != r["actions"]
              or any(m["source_vertices"] != m["blender_vertices"] or
                     m["distinct_triangles"] != m["blender_triangles"] for m in r["meshes"])]
    if errors:
        raise RuntimeError(f"Review {len(errors)} assets in {output}: {', '.join(errors)}")
    print(f"Verified {len(results)} assets. Mesh counts are in {output}.")


if __name__ == "__main__":
    main()
