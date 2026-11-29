bl_info = {
    "name": "NIFToolset Gamebryo Importer",
    "author": "NIFToolset",
    "version": (0, 1, 0),
    "blender": (5, 2, 0),
    "location": "File > Import > Gamebryo",
    "category": "Import-Export",
}
import bpy
from . import pickers, ui

classes = (pickers.ChooseAnimation, pickers.ChooseCompanion, pickers.ChooseTextures, ui.ImportGamebryo, ui.SelectClip, ui.ClipPanel)


def register():
    for cls in classes:
        bpy.utils.register_class(cls)
    bpy.types.TOPBAR_MT_file_import.append(ui.menu)


def unregister():
    bpy.types.TOPBAR_MT_file_import.remove(ui.menu)
    for cls in reversed(classes):
        bpy.utils.unregister_class(cls)
