"""Keep a byte-exact copy of input records, including unmapped Gamebryo types."""
import base64
import json
import zlib
from pathlib import Path
import bpy


from .streams import inventory as read_inventory


def keep(collection, paths):
    catalog = set(json.loads(Path(__file__).with_name("type_masks.json").read_text()))
    inventory = {}
    source_shapes = []
    for path in dict.fromkeys(paths):
        path = Path(path)
        blob = path.read_bytes()
        text = bpy.data.texts.new(f"{collection.name}/{path.name}.base85")
        text.use_fake_user = True
        text.write(base64.b85encode(zlib.compress(blob)).decode("ascii"))
        counts, records, shapes = read_inventory(blob)
        source_shapes.extend(shapes)
        inventory[str(path)] = {"packed_text": text.name, "blocks": counts, "block_offsets": records,
                                "outside_type_mask": sorted(counts.keys()-catalog)}
    report = bpy.data.texts.new(f"{collection.name}/source inventory.json")
    report.use_fake_user = True
    report.write(json.dumps(inventory, indent=2))
    collection["nif_inventory"] = report.name
    return source_shapes
