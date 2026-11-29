"""Run inside Blender 5.2 with the installed add-on and a Grand Fantasia monster folder."""
import json
from pathlib import Path
import sys
import tempfile

import bpy


def actions_for(asset, clip):
    owners = set(asset.objects)
    for obj in asset.objects:
        owners.update(slot.material.node_tree for slot in obj.material_slots if slot.material)
    return {track.strips[0].action for owner in owners if owner.animation_data
            for track in owner.animation_data.nla_tracks if track.name == clip and track.strips}


def verify(asset):
    rows = json.loads(bpy.data.texts[asset["nif_mesh_report"]].as_string())
    for row in rows:
        assert row["source_vertices"] == row["blender_vertices"], (asset.name, row)
        assert row["distinct_triangles"] == row["blender_triangles"], (asset.name, row)
    for clip in asset["nif_clips"]:
        assert len(actions_for(asset, clip)) == 1, (asset.name, clip)
        bpy.ops.niftoolset.select_clip(collection=asset.name, clip=clip)
        bpy.context.scene.frame_set(3)


def main():
    root = Path(sys.argv[sys.argv.index("--")+1])
    for name in ("M071.kfm", "animation/M248.kf", "M509.kfm", "M327.kfm", "model/M001.nif"):
        assert bpy.ops.import_scene.niftoolset(filepath=str(root/name)) == {'FINISHED'}
    with tempfile.TemporaryDirectory() as tmp:
        scene = str(Path(tmp)/"monsters.blend")
        bpy.ops.wm.save_as_mainfile(filepath=scene)
        bpy.ops.wm.open_mainfile(filepath=scene)
        for asset in bpy.data.collections:
            if "nif_mesh_report" in asset:
                verify(asset)
        asset = bpy.data.collections["M509"]
        bpy.ops.niftoolset.select_clip(collection=asset.name, clip="stand01")
        invisible = {obj for obj in asset.objects if obj.type == 'MESH' and obj.hide_render}
        bpy.ops.niftoolset.select_clip(collection=asset.name, clip="magic01")
        assert any(not obj.hide_render and not obj.hide_viewport for obj in invisible)
    print("NIFToolset mesh counts, shared Actions, visibility and save/reopen checks passed.")


if __name__ == "__main__":
    main()
