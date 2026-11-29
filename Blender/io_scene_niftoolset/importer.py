"""Run the isolated native decoder and construct one Blender asset collection."""
import json
from pathlib import Path
import subprocess
import tempfile
import bpy
from . import animation
from .nodes import archive, materials, meshes, topology
from .nodes.scene import annotate


def read_json(path):
    raw = path.read_bytes()
    try:
        return json.loads(raw)
    except UnicodeDecodeError:
        # Grand Fantasia also embeds traditional Chinese names in legacy NIF strings.
        return json.loads(raw.decode("cp950", errors="replace"))


def companion(path, chosen):
    if path.suffix.lower() != ".kf":
        return ""
    if chosen:
        model = Path(bpy.path.abspath(chosen))
        if model.is_file():
            return str(model)
    for directory in (path.parent, path.parent.parent / "model"):
        model = directory / (path.stem + ".nif")
        if model.is_file():
            return str(model)
    raise ValueError("Choose the companion model NIF for this KF in the import options.")


def load(context, path, model, textures, animation_file=""):
    # Native decode and Blender construction are a single import for undo/error recovery.
    groups = ("objects", "collections", "meshes", "materials", "images", "armatures",
              "lights", "cameras", "actions", "texts")
    before = {key: set(getattr(bpy.data, key)) for key in groups}
    try:
        return _load(context, path, model, textures, animation_file)
    except Exception:
        created = [item for key in groups for item in set(getattr(bpy.data, key))-before[key]]
        if created:
            bpy.data.batch_remove(created)
        raise


def _load(context, path, model, textures, animation_file):
    path = Path(path).resolve()
    secondary = animation_file if path.suffix.lower() == ".nif" else companion(path, model)
    if path.suffix.lower() == ".kfm":
        textures = str(path.parent/"texture")
    exe = Path(__file__).parent / "bin" / "NifBlenderReader.exe"
    if not exe.is_file():
        raise ValueError("The native reader is missing. Install the packaged Windows add-on ZIP.")
    with tempfile.TemporaryDirectory(prefix="niftoolset-") as folder:
        root = Path(folder)
        with (root/"reader.log").open("w") as log:
            result = subprocess.run([str(exe), str(path), folder, secondary],
                                    cwd=folder, stdout=log, stderr=subprocess.STDOUT,
                                    creationflags=subprocess.CREATE_NO_WINDOW)
        if result.returncode:
            lines = (root/"reader.log").read_text(errors="replace").splitlines()
            raise ValueError(next((s for s in reversed(lines) if "Import failed:" in s),
                                  f"Native reader exited with code {result.returncode}"))
        meta = read_json(root/"asset.json")
        scene_file = root/"scene.gltf"
        scene = read_json(scene_file)
        annotate(scene, meta["nodes"])
        for mat in scene.get("materials", []):
            if mat.get("name", "").startswith("NifMaterial_"):
                mat.setdefault("extras", {})["nif_material_index"] = int(mat["name"].split("_")[-1])
        if meta["materials"]:
            topology.restore(scene, meta["materials"], root)
        scene_file.write_text(json.dumps(scene), encoding="utf-8")
        old_objects = set(bpy.data.objects)
        old_materials = set(bpy.data.materials)
        if 'FINISHED' not in bpy.ops.import_scene.gltf(filepath=str(scene_file), disable_bone_shape=True, merge_vertices=False):
            raise ValueError("Blender could not construct the decoded scene")
    collection = bpy.data.collections.new(path.stem)
    context.collection.children.link(collection)
    objects = set(bpy.data.objects)-old_objects
    for obj in objects:
        for previous in list(obj.users_collection):
            previous.objects.unlink(obj)
        collection.objects.link(obj)
    fps = context.scene.render.fps / context.scene.render.fps_base
    actions = {tr.name: tr.strips[0].action for obj in objects if obj.animation_data
               for tr in obj.animation_data.nla_tracks if tr.strips}
    for mat in set(bpy.data.materials)-old_materials:
        if "nif_material_index" not in mat:
            continue
        spec = meta["materials"][mat["nif_material_index"]]
        sockets = materials.build(mat, spec, Path(meta["model"]), textures)
        owners = [o for o in objects if any(s.material == mat for s in o.material_slots)]
        if spec.get("hidden"):
            for owner in owners:
                owner.hide_render = owner.hide_viewport = True
        animation.bind(meta["clips"], spec, sockets, mat, owners, fps, actions)
    clips = {c["name"]: c["duration"] for c in meta["clips"]}
    for obj in objects:
        if obj.animation_data:
            for track in obj.animation_data.nla_tracks:
                if track.strips:
                    clips[track.name] = max(clips.get(track.name, 0), track.strips[0].action.frame_range[1]/fps)
    collection["nif_clips"] = clips
    shapes = archive.keep(collection, [str(path), *meta["sources"]])
    meshes.compare(collection, meta, objects, shapes)
    if clips:
        animation.select(collection, next(iter(clips)), context.scene)
    return collection



