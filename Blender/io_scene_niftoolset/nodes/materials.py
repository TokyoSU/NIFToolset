from pathlib import Path
import bpy
from . import uv


def build(material, spec, model, texture_dir):
    material.name = spec["label"] or "NIF Material"
    tree = material.node_tree
    surface = next(n for n in tree.nodes if n.type == 'BSDF_PRINCIPLED')
    surface.location = (370, 150)
    next(n for n in tree.nodes if n.type == "OUTPUT_MATERIAL").location = (720, 150)
    sockets = {"DIFF": surface.inputs["Base Color"],
               "SELF_ILLUM": surface.inputs["Emission Color"],
               "SPEC": surface.inputs["Specular Tint"]}
    surface.inputs["Emission Strength"].default_value = 1
    sockets["DIFF"].default_value = (*spec.get("diffuse", (1, 1, 1)), 1)
    sockets["SELF_ILLUM"].default_value = (*spec.get("emission", (0, 0, 0)), 1)
    sockets["SPEC"].default_value = (*spec.get("specular", (1, 1, 1)), 1)
    ambient = tree.nodes.new("ShaderNodeRGB")
    ambient.location = (100, -430)
    ambient.label = "Gamebryo ambient color"
    ambient.outputs[0].default_value = (*spec.get("ambient", (1, 1, 1)), 1)
    sockets["AMB"] = ambient.outputs[0]
    alpha = surface.inputs["Alpha"]
    alpha.default_value = spec["alpha"]
    path = Path(spec["texture"].replace(chr(92), "/"))
    dirs = [model.parent, model.parent / "texture", model.parent.parent / "texture"]
    if texture_dir:
        dirs.insert(0, Path(texture_dir))
    source = next((d / path.name for d in dirs if (d / path.name).is_file()), None)
    if source:
        image = tree.nodes.new("ShaderNodeTexImage")
        image.location = (-310, 160)
        image.image = bpy.data.images.load(str(source), check_existing=True)
        image.image.pack()
        tint = tree.nodes.new("ShaderNodeMixRGB")
        tint.location = (0, 200)
        tint.label = 'Texture tint'
        tint.blend_type = 'MULTIPLY'
        tint.inputs[0].default_value = 1
        tint.inputs[2].default_value = sockets["DIFF"].default_value
        tree.links.new(image.outputs["Color"], tint.inputs[1])
        tree.links.new(tint.outputs[0], sockets["DIFF"])
        sockets["DIFF"] = tint.inputs[2]
        if spec["textureAlpha"]:
            multiply = tree.nodes.new("ShaderNodeMath")
            multiply.location = (-50, -90)
            multiply.label = 'Texture and material alpha'
            multiply.operation = 'MULTIPLY'
            multiply.inputs[1].default_value = spec["alpha"]
            tree.links.new(image.outputs["Alpha"], multiply.inputs[0])
            opacity = multiply.outputs[0]
            if spec.get("cutout"):
                threshold = tree.nodes.new("ShaderNodeMath")
                threshold.location = (150, -160)
                threshold.label = 'Alpha cutoff'
                threshold.operation = 'GREATER_THAN'
                threshold.inputs[1].default_value = spec["cutoff"]
                tree.links.new(opacity, threshold.inputs[0])
                opacity = threshold.outputs[0]
            tree.links.new(opacity, alpha)
            alpha = multiply.inputs[1]
        sockets["uv"] = uv.wire(tree, image, spec.get("uv", uv.DEFAULT))
    sockets["alpha"] = alpha
    return sockets
