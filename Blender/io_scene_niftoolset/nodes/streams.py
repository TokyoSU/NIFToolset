"""Index length-delimited Gamebryo streams without instantiating their classes."""
from collections import Counter
import struct


def inventory(blob):
    start = blob.find(b"\n", 0, 128) + 1
    versions = (b"\x09\x00\x03\x14\x01", b"\x08\x00\x02\x14\x01")
    if not start or blob[start:start+5] not in versions:
        return {}, [], []
    count, types = struct.unpack_from("<IH", blob, start+9)
    pos = start+15

    def integer(offset):
        return struct.unpack_from("<I", blob, offset)[0]

    def string_table(length):
        nonlocal pos
        strings = []
        for _ in range(length):
            size = integer(pos)
            pos += 4
            strings.append(blob[pos:pos+size])
            pos += size
        return strings

    names = [raw.split(b"\x01", 1)[0].decode("ascii", errors="replace") for raw in string_table(types)]
    ids = struct.unpack_from(f"<{count}H", blob, pos)
    pos += count*2
    sizes = struct.unpack_from(f"<{count}I", blob, pos)
    pos += count*4
    string_count = integer(pos)
    pos += 8
    strings = string_table(string_count)
    pos += 4+4*integer(pos)
    blocks = []
    for type_id, size in zip(ids, sizes):
        if pos+size > len(blob):
            raise ValueError("Gamebryo block extends beyond the input file")
        blocks.append((names[type_id & 0x7fff], pos, size))
        pos += size
    shapes = []
    if blob[start:start+5] == versions[1]:
        for block, (kind, offset, _) in enumerate(blocks):
            if kind not in {"NiTriShape", "NiTriStrips"}:
                continue
            # NiObjectNET name, extra-data links, controller link. NiAVObject
            # flags, local transform, property links, and collision link follow.
            name_index = integer(offset)
            name = strings[name_index] if name_index != 0xffffffff else b""
            cursor = offset + 12 + 4*integer(offset+4) + 2 + 52
            cursor += 8+4*integer(cursor)
            data_index = integer(cursor)
            if data_index == 0xffffffff:
                continue
            data_type, data_offset, _ = blocks[data_index]
            if data_type not in {"NiTriShapeData", "NiTriStripsData"}:
                continue
            # NiGeometryData stores the vertex count immediately after the group ID.
            vertices, = struct.unpack_from("<H", blob, data_offset+4)
            try:
                decoded = name.decode("utf-8")
            except UnicodeDecodeError:
                decoded = name.decode("cp950", errors="replace")
            shapes.append(dict(name=decoded, kind=kind, block=block, data_block=data_index,
                               vertices=vertices))
    return dict(Counter(kind for kind, _, _ in blocks)), blocks, shapes
