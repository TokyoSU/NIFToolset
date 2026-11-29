"""Gamebryo texture transforms in Blender's bottom-left UV convention."""
from math import cos, sin

DEFAULT = (0, 0., 0., 0., 1., 1., .5, .5)
COMPONENT = dict(TT_TRANSLATE_U=1, TT_TRANSLATE_V=2, TT_ROTATE=3,
                 TT_SCALE_U=4, TT_SCALE_V=5)


def rows(state):
    method, u, v, angle, sx, sy, px, py = state
    c, s = cos(angle), sin(angle)
    if method == 1:  # 3ds Max
        a, b, d, e = sx*c, sx*s, -sy*s, sy*c
        x = px+a*(-px-u)+b*(-py+v)
        y = py+d*(-px-u)+e*(-py+v)
    elif method == 2:  # Maya
        a, b, d, e = c*sx, -s*sy, -s*sx, -c*sy
        x = (u-px)*c+(-v-py+1)*s+px
        y = (-u+px)*s+(-v-py+1)*c+py
    else:  # legacy Maya
        a, b, d, e = c*sx, -s*sy, s*sx, c*sy
        x = (u-px)*c-(v-py)*s+px
        y = (u-px)*s+(v-py)*c+py
    return (a, -b, b+x), (-d, e, 1-e-y)


def wire(tree, image, state):
    nodes, link = tree.nodes, tree.links.new
    uv = nodes.new("ShaderNodeTexCoord")
    uv.location = (-1200, 40)
    homogeneous = nodes.new("ShaderNodeVectorMath")
    homogeneous.location = (-1000, 40)
    homogeneous.label = 'Source UV coordinates'
    homogeneous.operation = 'ADD'
    homogeneous.inputs[1].default_value = (0, 0, 1)
    link(uv.outputs["UV"], homogeneous.inputs[0])
    combine = nodes.new("ShaderNodeCombineXYZ")
    combine.location = (-530, 40)
    sockets = []
    for i, row in enumerate(rows(state)):
        dot = nodes.new("ShaderNodeVectorMath")
        dot.location = (-770, 170-260*i)
        dot.operation = 'DOT_PRODUCT'
        dot.label = f"NIF UV {'UV'[i]} row"
        dot.inputs[1].default_value = row
        link(homogeneous.outputs[0], dot.inputs[0])
        link(dot.outputs["Value"], combine.inputs[i])
        sockets.append(dot.inputs[1])
    link(combine.outputs[0], image.inputs["Vector"])
    return sockets
