"""Sequence optional file pickers after Blender releases the current browser."""
from pathlib import Path
import bpy
from bpy.props import BoolProperty, StringProperty
from bpy_extras.io_utils import ImportHelper


def next_browser(operator, **values):
    def open_picker():
        windows = list(bpy.context.window_manager.windows)
        # A file selector may use a temporary window or reuse an editor area.
        for window in windows:
            for area in window.screen.areas:
                if area.type == 'FILE_BROWSER' and getattr(area.spaces.active, "active_operator", None):
                    return .1
        for window in windows:
            for area in window.screen.areas:
                if area.type == 'FILE_BROWSER':
                    continue
                region = next((r for r in area.regions if r.type == 'WINDOW'), None)
                if region:
                    with bpy.context.temp_override(window=window, area=area, region=region):
                        operator('INVOKE_DEFAULT', **values)
                    return None
        return None
    bpy.app.timers.register(open_picker, first_interval=.1)


class ChooseCompanion(bpy.types.Operator, ImportHelper):
    bl_idname = "niftoolset.choose_companion"
    bl_label = "Select Companion Model NIF"
    filter_glob: StringProperty(default="*.nif", options={'HIDDEN'})
    asset_path: StringProperty(options={'HIDDEN'})
    choose_textures: BoolProperty(options={'HIDDEN'})

    def execute(self, context):
        if self.choose_textures:
            next_browser(bpy.ops.niftoolset.choose_textures, asset_path=self.asset_path,
                         companion_model=self.filepath, directory=str(Path(self.asset_path).parent))
            return {'FINISHED'}
        return bpy.ops.import_scene.niftoolset('EXEC_DEFAULT', filepath=self.asset_path, choose_model=False, choose_textures=False,
                                               companion_model=self.filepath)


class ChooseAnimation(bpy.types.Operator, ImportHelper):
    bl_idname = "niftoolset.choose_animation"
    bl_label = "Select Animation KF"
    filter_glob: StringProperty(default="*.kf", options={'HIDDEN'})
    asset_path: StringProperty(options={'HIDDEN'})
    choose_textures: BoolProperty(options={'HIDDEN'})

    def execute(self, context):
        if self.choose_textures:
            next_browser(bpy.ops.niftoolset.choose_textures, asset_path=self.asset_path,
                         animation_file=self.filepath, directory=str(Path(self.asset_path).parent))
            return {'FINISHED'}
        return bpy.ops.import_scene.niftoolset('EXEC_DEFAULT', filepath=self.asset_path,
                                               animation_file=self.filepath, choose_animation=False,
                                               choose_textures=False)


class ChooseTextures(bpy.types.Operator):
    bl_idname = "niftoolset.choose_textures"
    bl_label = "Select Texture Folder"
    directory: StringProperty(subtype='DIR_PATH', options={'HIDDEN'})
    asset_path: StringProperty(options={'HIDDEN'})
    animation_file: StringProperty(options={'HIDDEN'})
    companion_model: StringProperty(options={'HIDDEN'})

    def invoke(self, context, event):
        context.window_manager.fileselect_add(self)
        return {'RUNNING_MODAL'}

    def execute(self, context):
        return bpy.ops.import_scene.niftoolset('EXEC_DEFAULT', filepath=self.asset_path, choose_model=False, choose_textures=False,
                                               companion_model=self.companion_model,
                                               choose_animation=False, animation_file=self.animation_file,
                                               texture_dir=self.directory)
