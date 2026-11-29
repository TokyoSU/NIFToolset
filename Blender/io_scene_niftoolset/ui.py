from pathlib import Path
import bpy
from bpy.props import BoolProperty, StringProperty
from bpy_extras.io_utils import ImportHelper
from . import animation, importer
from .pickers import next_browser


class ImportGamebryo(bpy.types.Operator, ImportHelper):
    bl_idname = "import_scene.niftoolset"
    bl_label = "Import Gamebryo Asset"
    bl_options = {'REGISTER', 'UNDO'}
    filter_glob: StringProperty(default="*.kfm;*.kf;*.nif", options={'HIDDEN'})
    companion_model: StringProperty(options={'HIDDEN', 'SKIP_SAVE'})
    animation_file: StringProperty(options={'HIDDEN', 'SKIP_SAVE'})
    choose_animation: BoolProperty(name="Choose an animation KF", options={'SKIP_SAVE'})
    texture_dir: StringProperty(options={'HIDDEN', 'SKIP_SAVE'})
    choose_model: BoolProperty(name="Choose companion NIF after selecting KF", options={'SKIP_SAVE'})
    choose_textures: BoolProperty(name="Choose texture folder after selecting asset", options={'SKIP_SAVE'})

    def draw(self, context):
        params = getattr(context.space_data, "params", None)
        selected = getattr(params, "filename", "") or self.filepath
        ext = Path(selected).suffix.lower()
        if ext == ".kfm":
            self.layout.label(text="Uses the manifest and nearby texture folder.")
        elif ext in {".nif", ".kf"}:
            self.layout.prop(self, "choose_animation" if ext == ".nif" else "choose_model")
            self.layout.prop(self, "choose_textures")

    def execute(self, context):
        path = Path(self.filepath)
        if path.suffix.lower() == ".kf" and not bpy.app.background:
            need_model = self.choose_model
            if not need_model:
                try:
                    importer.companion(path, self.companion_model)
                except ValueError:
                    need_model = True
            if need_model:
                next_browser(bpy.ops.niftoolset.choose_companion, asset_path=self.filepath,
                             choose_textures=self.choose_textures,
                             filepath=str(path.with_suffix(".nif")))
                return {'FINISHED'}
        if path.suffix.lower() == ".nif" and self.choose_animation and not bpy.app.background:
            next_browser(bpy.ops.niftoolset.choose_animation, asset_path=self.filepath,
                         choose_textures=self.choose_textures,
                         filepath=str(path.parent.parent/"animation"/path.with_suffix(".kf").name))
            return {'FINISHED'}
        if path.suffix.lower() != ".kfm" and self.choose_textures and not bpy.app.background:
            next_browser(bpy.ops.niftoolset.choose_textures, asset_path=self.filepath,
                         companion_model=self.companion_model, animation_file=self.animation_file, directory=str(path.parent))
            return {'FINISHED'}
        try:
            asset = importer.load(context, self.filepath, self.companion_model, self.texture_dir, self.animation_file)
        except (OSError, RuntimeError, ValueError) as error:
            self.report({'ERROR'}, str(error))
            return {'CANCELLED'}
        self.report({'INFO'}, f"Imported {asset.name} with {len(asset['nif_clips'])} clips")
        return {'FINISHED'}


class SelectClip(bpy.types.Operator):
    bl_idname = "niftoolset.select_clip"
    bl_label = "Select NIF Clip"
    collection: StringProperty()
    clip: StringProperty()

    def execute(self, context):
        animation.select(bpy.data.collections[self.collection], self.clip, context.scene)
        return {'FINISHED'}


class ClipPanel(bpy.types.Panel):
    bl_label = "Gamebryo Clips"
    bl_idname = "VIEW3D_PT_niftoolset"
    bl_space_type = 'VIEW_3D'
    bl_region_type = 'UI'
    bl_category = "NIFToolset"

    def draw(self, context):
        obj = context.active_object
        assets = [c for c in obj.users_collection if "nif_clips" in c] if obj else []
        if not assets:
            self.layout.label(text="Select an imported monster.")
        for asset in assets:
            self.layout.label(text=asset.name)
            for name in asset["nif_clips"]:
                button = self.layout.operator(SelectClip.bl_idname, text=name,
                                              depress=name == asset.get("nif_active_clip"))
                button.collection = asset.name
                button.clip = name


def menu(self, context):
    self.layout.operator(ImportGamebryo.bl_idname, text="Gamebryo (.kfm, .kf, .nif)")
