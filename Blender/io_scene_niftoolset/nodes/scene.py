"""Attach Blender camera/light data to the decoded Gamebryo node hierarchy."""
from math import atan, radians
from mathutils import Matrix


def annotate(scene, records):
    sources = {name: (kind, mask, fields) for name, kind, mask, fields in records}
    rotation = Matrix(((0, 0, -1), (1, 0, 0), (0, -1, 0))).to_quaternion()
    for node in list(scene.get("nodes", [])):
        source = sources.get(node.get("name"))
        if source is None:
            continue
        kind, mask, fields = source
        node.setdefault("extras", {}).update(nif_type=kind, nif_type_mask=mask)
        if "billboard" in fields:
            node["extras"]["nif_billboard_mode"] = fields["billboard"]
        child = {"name": node["name"]+" optics",
                 "rotation": [rotation.x, rotation.y, rotation.z, rotation.w]}
        if "frustum" in fields:
            ortho, left, right, bottom, top, near, far = fields["frustum"]
            if near <= 0 or far <= near or top <= bottom or right <= left:
                continue
            cameras = scene.setdefault("cameras", [])
            child["camera"] = len(cameras)
            if ortho:
                cameras.append({"type": "orthographic", "orthographic": {
                    "xmag": (right-left)/2, "ymag": (top-bottom)/2, "znear": near, "zfar": far}})
            else:
                cameras.append({"type": "perspective", "perspective": {
                    "yfov": 2*atan((top-bottom)/2), "aspectRatio": (right-left)/(top-bottom),
                    "znear": near, "zfar": far}})
        elif "light" in fields and kind != "NiAmbientLight":
            r, g, b, intensity, radius = fields["light"]
            lighting = scene.setdefault("extensions", {}).setdefault("KHR_lights_punctual", {})
            lights = lighting.setdefault("lights", [])
            child["extensions"] = {"KHR_lights_punctual": {"light": len(lights)}}
            light_type = {"NiDirectionalLight": "directional", "NiSpotLight": "spot"}.get(kind, "point")
            light = {"type": light_type, "color": [r,g,b], "intensity": max(0, intensity)}
            if radius > 0 and light_type != "directional":
                light["range"] = radius
            if light_type == "spot":
                light["spot"] = {"outerConeAngle": min(radians(90), max(.0001, radians(fields["spot"])))}
            lights.append(light)
            used = scene.setdefault("extensionsUsed", [])
            if "KHR_lights_punctual" not in used:
                used.append("KHR_lights_punctual")
        else:
            continue
        node.setdefault("children", []).append(len(scene["nodes"]))
        scene["nodes"].append(child)
