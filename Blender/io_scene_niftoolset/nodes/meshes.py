"""Compare decoded source mesh counts against the actual imported Blender mesh data."""
from collections import defaultdict
import json
import bpy


def compare(asset, meta, objects, shapes):
    rows = {}
    for name, kind, _, fields in meta["nodes"]:
        if "mesh_id" in fields:
            rows[fields["mesh_id"]] = dict(name=name, kind=kind, source_vertices=fields["vertices"],
                source_primitives=fields["primitives"], primitive_type=fields["primitive_type"],
                decoded_vertices=0, decoded_triangles=0, distinct_triangles=0, blender_vertices=0, blender_triangles=0,
                objects=[])
    for part in meta["materials"]:
        row = rows.get(part["mesh_id"])
        if row:
            row["decoded_vertices"] += part["export_vertices"]
            row["decoded_triangles"] += part["export_triangles"]
            row["distinct_triangles"] += part["unique_triangles"]
    for obj in objects:
        if obj.type != 'MESH':
            continue
        mesh_ids = {meta["materials"][s.material["nif_material_index"]]["mesh_id"]
                    for s in obj.material_slots if s.material and "nif_material_index" in s.material}
        if len(mesh_ids) != 1:
            raise ValueError(f"Could not identify source of Blender mesh {obj.name}: {mesh_ids}")
        row = rows[mesh_ids.pop()]
        row["objects"].append(obj.name)
        row["blender_vertices"] += len(obj.data.vertices)
        obj.data.calc_loop_triangles()
        row["blender_triangles"] += len(obj.data.loop_triangles)
    source_blocks = defaultdict(list)
    for shape in shapes:
        source_blocks[(shape["name"], shape["kind"], shape["vertices"])].append(shape)
    report = list(rows.values())
    for row in report:
        blocks = source_blocks.get((row["name"], row["kind"], row["source_vertices"]))
        if blocks:
            source = blocks.pop()
            row.update(file_block=source["block"], file_vertices=source["vertices"])
    for blocks in source_blocks.values():
        for source in blocks:
            report.append(dict(name=source["name"], kind=source["kind"], file_block=source["block"],
                               file_vertices=source["vertices"], source_vertices=source["vertices"],
                               blender_vertices=0, distinct_triangles=0, blender_triangles=0,
                               objects=[], status="Source block missing from decoded scene"))
    text = bpy.data.texts.new(f"{asset.name}/mesh counts.json")
    text.use_fake_user = True
    text.write(json.dumps(report, indent=2))
    asset["nif_mesh_report"] = text.name
