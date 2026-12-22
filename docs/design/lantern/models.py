"""The solid things of Lantern Hollow as GLB files: the arch, the gate that stands in it, and the well.

Metres, y up, the front towards +z, the middle of the foot at the origin. Every block is a solid of its own with
cut edges, because it's the edges that catch the light of a lantern walking past.
"""
import json
import math
import random
import struct

# Name: color, roughness, whether it shows the picture of stone.
MATERIALS = {"stone": ("#FFFFFF", .9, True), "stone_shade": ("#D6D6E2", .9, True), "stone_dark": ("#B0B1C6", .95, True),
             "iron": ("#3A3550", .55, False), "timber": ("#6B5160", .85, False), "slate": ("#4A4E7C", .7, False),
             "water": ("#141B34", .15, False)}


def linear(text):
    v = [int(text[i:i + 2], 16) / 255 for i in (1, 3, 5)]
    return [round(c / 12.92 if c <= .04045 else ((c + .055) / 1.055) ** 2.4, 5) for c in v]


class Model:
    def __init__(self):
        self.parts = {}

    def face(self, material, points):
        """One flat side, given counterclockwise as seen from outside."""
        u, v = ([b - a for a, b in zip(points[0], points[k])] for k in (1, 2))
        n = [u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]]
        length = math.sqrt(sum(c * c for c in n))
        n = [c / length for c in n]
        axis = max(range(3), key=lambda i: abs(n[i]))  # The picture is laid on from the side it faces.
        position, normal, uv, index = self.parts.setdefault(material, ([], [], [], []))
        first = len(position)
        for p in points:
            position.append(p)
            normal.append(n)
            uv.append(((p[2], -p[1]), (p[0], p[2]), (p[0], -p[1]))[axis])
        for k in range(1, len(points) - 1):
            index += [first, first + k, first + k + 1]

    def block(self, material, center, size, cut=.03, shape=lambda p: p):
        """A box with its edges cut off. `shape` moves each point, to bend or turn the box."""
        half = [s / 2 for s in size]

        def at(i, side, a, b):  # A corner of the side that faces axis i.
            j, k = (i + 1) % 3, (i + 2) % 3
            p = [0, 0, 0]
            p[i], p[j], p[k] = side * half[i], a * (half[j] - cut), b * (half[k] - cut)
            return tuple(shape([c + q for c, q in zip(center, p)]))

        def add(ring, outwards):
            self.face(material, ring if outwards else ring[::-1])

        for i in range(3):
            for s in (1, -1):
                add([at(i, s, a, b) for a, b in ((-1, -1), (1, -1), (1, 1), (-1, 1))], s > 0)
            j, k = (i + 1) % 3, (i + 2) % 3
            for sj in (1, -1):  # The four cut edges along axis i.
                for sk in (1, -1):
                    add([at(j, sj, sk, -1), at(k, sk, -1, sj), at(k, sk, 1, sj), at(j, sj, sk, 1)], sj * sk > 0)
        for a in (1, -1):
            for b in (1, -1):
                for c in (1, -1):
                    add([at(0, a, b, c), at(1, b, c, a), at(2, c, a, b)], a * b * c > 0)

    def spike(self, material, x, y, radius, height):
        """Four sides that meet in a point above."""
        ring = [(x - radius, y, radius), (x + radius, y, radius), (x + radius, y, -radius), (x - radius, y, -radius)]
        for i in range(4):
            self.face(material, [ring[i], ring[(i + 1) % 4], (x, y + height, 0)])

    def glb(self, name, stone_png):
        binary, views, accessors, primitives, materials = bytearray(), [], [], [], []

        def view(data, **more):
            binary.extend(b"\0" * (-len(binary) % 4))
            views.append({"buffer": 0, "byteOffset": len(binary), "byteLength": len(data), **more})
            binary.extend(data)
            return len(views) - 1

        def accessor(values, kind, **more):
            data = struct.pack(f"<{len(values) * len(values[0])}f", *(c for v in values for c in v))
            accessors.append({"bufferView": view(data, target=34962), "componentType": 5126, "count": len(values),
                              "type": kind, **more})
            return len(accessors) - 1

        for material, (position, normal, uv, index) in self.parts.items():
            stored = [struct.unpack("<3f", struct.pack("<3f", *p)) for p in position]
            low, high = [min(c) for c in zip(*stored)], [max(c) for c in zip(*stored)]
            attributes = {"POSITION": accessor(stored, "VEC3", min=low, max=high), "NORMAL": accessor(normal, "VEC3"),
                          "TEXCOORD_0": accessor([(u / 2, v / 2) for u, v in uv], "VEC2")}  # The picture is 2 m wide.
            accessors.append({"bufferView": view(struct.pack(f"<{len(index)}H", *index), target=34963),
                              "componentType": 5123, "count": len(index), "type": "SCALAR"})
            primitives.append({"attributes": attributes, "indices": len(accessors) - 1, "material": len(materials)})
            color, rough, pictured = MATERIALS[material]
            surface = {"baseColorFactor": linear(color) + [1], "metallicFactor": 0, "roughnessFactor": rough}
            if pictured:
                surface["baseColorTexture"] = {"index": 0}
            materials.append({"name": material, "pbrMetallicRoughness": surface})
        doc = {"asset": {"version": "2.0"}, "scene": 0, "scenes": [{"nodes": [0]}], "nodes": [{"name": name, "mesh": 0}],
               "meshes": [{"name": name, "primitives": primitives}], "materials": materials}
        if any(MATERIALS[material][2] for material in self.parts):
            doc.update(images=[{"name": "stone", "bufferView": view(stone_png), "mimeType": "image/png"}],
                       samplers=[{"wrapS": 10497, "wrapT": 10497}], textures=[{"source": 0, "sampler": 0}])
        binary.extend(b"\0" * (-len(binary) % 4))
        doc.update(buffers=[{"byteLength": len(binary)}], bufferViews=views, accessors=accessors)
        text = json.dumps(doc, separators=(",", ":")).encode()
        text += b" " * (-len(text) % 4)
        return (struct.pack("<4sII", b"glTF", 2, 28 + len(text) + len(binary)) + struct.pack("<I4s", len(text), b"JSON")
                + text + struct.pack("<I4s", len(binary), b"BIN\0") + bytes(binary))


def stone_of(rng):
    return rng.choice(("stone", "stone", "stone_shade", "stone_shade", "stone_dark"))


def arch():
    """3.8 metres wide and 4.1 high, around an opening of 2 by 3."""
    m, rng = Model(), random.Random(3)

    def loose():
        return rng.uniform(-.015, .015)

    for side in (-1, 1):
        x = side * 1.4
        m.block("stone_dark", (x, .15, 0), (.96, .3, .98), .05)
        for row in range(4):
            y = .3 + .425 * (row + .5)
            if row % 2:
                m.block(stone_of(rng), (x + loose(), y, loose()), (.8, .41, .8), .045)
            else:
                split = rng.uniform(-.08, .08)
                m.block(stone_of(rng), (x - .2 + split / 2, y, loose()), (.39 + split, .41, .8), .045)
                m.block(stone_of(rng), (x + .2 + split / 2, y, loose()), (.39 - split, .41, .8), .045)

    def bend(p):  # Across becomes the way along a half circle, up the way out from its middle.
        return -math.cos(p[0]) * p[1], 2 + math.sin(p[0]) * p[1], p[2]

    for i in range(9):
        key = i == 4
        outer, deep = (2.08, .96) if key else (1.8, .8)
        size = (math.pi / 9 - .012, outer - 1, deep)
        m.block("stone" if key else stone_of(rng), (math.pi * (i + .5) / 9, (1 + outer) / 2, 0), size, .028, bend)
    return m


def gate():
    """Bars with points that follow the arch, 2 metres wide and 2.9 high. It opens by sinking into the ground."""
    m = Model()
    for i in range(7):
        x = -.84 + .28 * i
        top = 1.72 + math.sqrt(.95 ** 2 - x * x)
        m.block("iron", (x, top / 2, 0), (.075, top, .075), .018)
        m.spike("iron", x, top - .01, .06, .22)
    for y in (.35, 1.15, 1.95):
        m.block("iron", (0, y, .01), (1.94, .11, .13), .025)
    m.block("iron", (0, 1.15, .09), (.34, .34, .08), .03)
    return m


def well():
    """2 metres wide and 2.5 high: a round wall, two posts and a roof."""
    m, rng, count = Model(), random.Random(8), 12

    def bend(turn):
        return lambda p: (math.sin(p[0] + turn) * p[2], p[1], math.cos(p[0] + turn) * p[2])

    for row in range(2):
        for i in range(count):
            m.block(stone_of(rng), (0, .18 + .37 * row, .8 + rng.uniform(-.012, .012)),
                    (math.tau / count - .02, .355, .26), .035, bend(math.tau * (i + row / 2) / count))
    for i in range(count):
        m.block("stone", (0, .8, .81), (math.tau / count - .014, .13, .36), .03, bend(math.tau * i / count))
    m.face("water", [(math.sin(math.tau * i / 24) * .69, .45, math.cos(math.tau * i / 24) * .69) for i in range(24)])
    for side in (-1, 1):
        m.block("timber", (side * .8, 1.42, 0), (.13, 1.15, .13), .025)
    m.block("timber", (0, 1.62, 0), (1.5, .11, .11), .035)

    def slope(turned):  # Both halves of the roof hang from the ridge; one is the other turned around.
        def place(p):
            y, z = 2.36 - p[2] * .62 + p[1] * .78, p[2] * .78 + p[1] * .62
            return (-p[0], y, -z) if turned else (p[0], y, z)
        return place

    for turned in (False, True):
        for row in range(3):
            m.block("slate", (0, .05 - .014 * row, .13 + .245 * row), (2 - .06 * (row % 2), .06, .27), .018, slope(turned))
    m.block("timber", (0, 2.42, 0), (2.06, .1, .12), .03)
    return m


MODELS = {"arch": arch, "gate": gate, "well": well}
