"""Bind source clips to Blender action slots and synchronized NLA tracks."""
from math import ceil
import bpy
from .nodes import uv


def bag(owner, name, actions):
    data = owner.animation_data_create()
    track = data.nla_tracks.get(name)
    if track and track.strips:
        strip = track.strips[0]
        action, slot = strip.action, strip.action_slot
        return action.layers[0].strips[0].channelbag(slot, ensure=True)
    action = actions.get(name)
    if action is None:
        action = actions[name] = bpy.data.actions.new(name)
    slot = action.slots.new(owner.id_type, owner.name)
    layer = action.layers[0] if action.layers else action.layers.new("NIF")
    keystrip = layer.strips[0] if layer.strips else layer.strips.new(type='KEYFRAME')
    channels = keystrip.channelbag(slot, ensure=True)
    track = data.nla_tracks.new()
    track.name = name
    strip = track.strips.new(name, 0, action)
    strip.action_slot = slot
    track.mute = True
    return channels


def curve(channels, path, index, keys, step=False):
    if not keys:
        return
    fc = channels.fcurves.find(path, index=index)
    if fc:
        channels.fcurves.remove(fc)
    fc = channels.fcurves.new(path, index=index)
    fc.keyframe_points.add(len(keys))
    fc.keyframe_points.foreach_set("co", [v for pair in keys for v in pair])
    for pt in fc.keyframe_points:
        pt.interpolation = 'CONSTANT' if step else 'LINEAR'
    fc.update()


def bind(clips, spec, sockets, material, objects, fps, actions):
    def applicable(track):
        return track["target"] in spec["ancestors"] and track["keys"]

    # Restore authored defaults when switching into a clip that omits a channel.
    templates = {(tr["target"], tr["type"], tr["id"]): tr
                 for clip in clips for tr in clip["tracks"] if applicable(tr)}
    for clip in clips:
        uv_tracks = {}
        active = {(tr["target"], tr["type"], tr["id"]): tr
                  for tr in clip["tracks"] if applicable(tr)}
        for signature, template in templates.items():
            tr = active.get(signature)
            if tr is None:
                target, kind, cid = signature
                if kind == "NiVisController":
                    default = [float(not spec.get("hidden", False))]
                elif kind == "NiTextureTransformController" and cid[4:] in uv.COMPONENT:
                    default = [spec.get("uv", uv.DEFAULT)[uv.COMPONENT[cid[4:]]]]
                elif kind == "NiAlphaController":
                    default = [spec["alpha"]]
                elif cid in sockets:
                    default = list(sockets[cid].default_value)[:len(template["keys"][0])-1]
                else:
                    continue
                tr = {**template, "keys": [[0., *default]]}
            kind, cid, keys = tr["type"], tr["id"], tr["keys"]
            if kind == "NiVisController":
                for obj in objects:
                    group = bag(obj, clip["name"], actions)
                    times = [(t*fps, float(v < .5)) for t, v in keys]
                    for prop in ("hide_render", "hide_viewport"):
                        curve(group, prop, 0, times, True)
            elif kind == "NiTextureTransformController":
                if cid.startswith("0-0-") and cid[4:] in uv.COMPONENT:
                    uv_tracks[uv.COMPONENT[cid[4:]]] = keys
            else:
                socket = sockets.get("alpha" if kind == "NiAlphaController" else cid)
                if socket is None:
                    continue
                group = bag(material.node_tree, clip["name"], actions)
                for component in range(len(keys[0])-1):
                    curve(group, socket.path_from_id("default_value"), component,
                          [(key[0]*fps, key[component+1]) for key in keys])
        if uv_tracks and "uv" in sockets:
            samples = max(map(len, uv_tracks.values()))
            reference = max(uv_tracks.values(), key=len)
            baked = []
            for i in range(samples):
                state = list(spec.get("uv", uv.DEFAULT))
                for component, keys in uv_tracks.items():
                    state[component] = keys[min(i, len(keys)-1)][1]
                baked.append(uv.rows(state))
            group = bag(material.node_tree, clip["name"], actions)
            for row, socket in enumerate(sockets["uv"]):
                for component in range(3):
                    curve(group, socket.path_from_id("default_value"), component,
                          [(key[0]*fps, value[row][component]) for key, value in zip(reference, baked)])


def select(collection, name, scene):
    owners = set(collection.all_objects)
    for obj in collection.all_objects:
        for slot in obj.material_slots:
            if slot.material and slot.material.node_tree:
                owners.add(slot.material.node_tree)
    for owner in owners:
        data = owner.animation_data
        if data:
            track = data.nla_tracks.get(name)
            if track and track.strips:
                strip = track.strips[0]
                data.action = strip.action
                data.action_slot = strip.action_slot
            else:
                data.action = None
    fps = scene.render.fps / scene.render.fps_base
    scene.frame_start = 0
    scene.frame_end = max(1, ceil(collection["nif_clips"][name]*fps))
    scene.frame_set(0)
    collection["nif_active_clip"] = name

