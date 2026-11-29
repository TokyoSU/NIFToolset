"""Supply original NIF indices and influences to Blender's armature importer."""
import numpy as np


def restore(scene, materials, root):
    source = (root/"topology.bin").read_bytes()
    output = bytearray()
    buffer = len(scene["buffers"])
    scene["buffers"].append({"uri": "indexed.bin", "byteLength": 0})

    def accessor(values, dtype, shape, component, bounds=False):
        values = np.ascontiguousarray(values, dtype=dtype)
        output.extend(bytes((-len(output)) % 4))
        view = len(scene["bufferViews"])
        scene["bufferViews"].append({"buffer": buffer, "byteOffset": len(output),
                                     "byteLength": values.nbytes})
        output.extend(values.tobytes())
        data = {"bufferView": view, "componentType": component, "count": len(values), "type": shape}
        if bounds:
            data.update(min=values.min(axis=0).tolist(), max=values.max(axis=0).tolist())
        scene["accessors"].append(data)
        return len(scene["accessors"])-1

    skin_for_mesh = {n["mesh"]: scene["skins"][n["skin"]] for n in scene.get("nodes", [])
                     if "mesh" in n and "skin" in n}
    for mi, mesh in enumerate(scene.get("meshes", [])):
        skin = skin_for_mesh.get(mi)
        for prim in list(mesh["primitives"]):
            material = scene["materials"][prim["material"]]
            idx = material["extras"]["nif_material_index"]
            part = materials[idx]
            layout = part["topology"]
            nv = part["export_vertices"]
            def read(key, dtype, count):
                return np.frombuffer(source, dtype=dtype, count=count, offset=layout[key])

            positions = read("positions", "<f4", nv*3).reshape(nv, 3)
            attr = {"POSITION": accessor(positions, "<f4", "VEC3", 5126, True)}
            if "normals" in layout:
                normals = read("normals", "<f4", nv*3).reshape(nv, 3)
                attr["NORMAL"] = accessor(normals, "<f4", "VEC3", 5126)
            if "uv" in layout:
                uv = read("uv", "<f4", nv*2).reshape(nv, 2)
                attr["TEXCOORD_0"] = accessor(uv, "<f4", "VEC2", 5126)
            if "bones" in layout:
                joints = {scene["nodes"][joint]["name"]: i for i, joint in enumerate(skin["joints"])}
                remap = np.array([joints[name] for name in layout["bones"]], dtype="<u2")
                packed = np.dtype([("j", "<u2", 4), ("w", "<f4", 4)])
                sets = read("influences", packed, nv*layout["sets"]).reshape(-1, nv)
                for n, group in enumerate(sets):
                    attr[f"JOINTS_{n}"] = accessor(remap[group["j"]], "<u2", "VEC4", 5123)
                    attr[f"WEIGHTS_{n}"] = accessor(group["w"], "<f4", "VEC4", 5126)
            indices = read("indices", "<u4", part["export_triangles"]*3)
            faces = np.sort(indices.reshape(-1,3), axis=1)
            part["unique_triangles"] = len(np.unique(faces, axis=0))
            prim.update(attributes=attr, indices=accessor(indices, "<u4", "SCALAR", 5125))
            # Blender creates vertices only for referenced indices. A POINTS primitive
            # retains genuinely loose source vertices without adding geometry to render.
            unused = np.setdiff1d(np.arange(nv, dtype="<u4"), indices)
            if len(unused):
                mesh["primitives"].append({"attributes": attr, "material": prim["material"],
                                           "mode": 0, "indices": accessor(unused,"<u4","SCALAR",5125)})
    scene["buffers"][buffer]["byteLength"] = len(output)
    (root/"indexed.bin").write_bytes(output)
