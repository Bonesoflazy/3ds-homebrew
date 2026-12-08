"""Makes a moving HOME Menu banner (a CGFX "extended banner") from a settings file: a background picture filling
the top screen, and a picture (a sprite) sliding across it, alone or as an endless row, looping. Used by an app's Makefile for `make cia`:

    python tools/banner3d.py meta/banner3d.txt build/banner.cgfx [--preview meta/banner_preview.gif]

Paths in the settings file are relative to the folder the command runs in (the app's folder).

How it works: it writes a small glTF scene (two flat squares, the sprite's square moving with a node translation)
and converts it with pycgfx (https://github.com/skyfloogle/pycgfx, commit 6c2e0cd5, plus CBC for YANBF's two
fixes from https://github.com/daaaaavia/CBC-for-YANBF/blob/main/patches/pycgfx.patch), kept in tools/bin/pycgfx.
CBC for YANBF has tested banners from that exact pycgfx on a real New 3DS XL, and one guide on GBAtemp found that
moving whole meshes this way (node translation, rotation, scale) is the kind of banner animation that works on real
hardware. After conversion it makes two changes:
  * the materials are unlit (texture combiner stages 1 and 2 pass the texture through instead of multiplying
    by the HOME Menu's lights), so the pictures show their painted colours;
  * the textures use 16-bit formats with more colour than pycgfx's RGBA4 (RGB565 behind, RGBA5551 for the
    sprite; settings can pick RGBA4). pycgfx notes that RGBA8 breaks the HOME Menu, so it's not offered.
The HOME Menu's banner camera (from pycgfx's banner-camera.gltf): at (0, 1, 44.786) looking down -Z, 30 degrees
tall, 5:3. At Z = 0 the top screen shows X -20..20 and Y -11..13: 10 screen pixels per unit.
The HOME Menu spins pycgfx banners: on a real 3DS this one turned round and round about the vertical axis like a
3D title (2026-12-07), whatever its nodes were called (first under a node named COMMON, then with none), and
pycgfx's own demo recordings from a HOME Menu (cesium_demo.gif, normal_demo.gif) turn the same way. bannertool's
flat-picture banners don't. A billboard *holder* (an empty Y-axis billboard node named "name" with the pictures as
its children) didn't help either: a billboard turns only its own bone, not its children.
The layout now copies https://github.com/GabeSud0/pokeplatinum-3ds (tools/banner3d, about 30 tests on a New 3DS XL,
which found "it spins every banner one turn per 10 seconds, faster when you blow into the microphone"):
  * the background's own bone is a screen-facing billboard (BillboardMode.Screen) at the origin, its picture placed
    by its vertices, so a spin never turns or moves it (their portal and logo);
  * the moving row sits under "autorotate", an empty bone at the origin that turns once per 10 s the other way
    (their Giratina, like Pokemon Y's y_autorotate bone), so the row stays still; the loop is a whole number of
    turns (the row's speed is rounded to fit);
  * their unlit materials, and no material animations (not safe on the HOME Menu).
Their other findings: keep the normals, and the HOME Menu remembers a title's banner until the title is deleted and
installed again (CIA Receiver's delete-then-install was enough). That layout stopped the spin on the user's old 3DS.
The HOME Menu then showed the banner only inside an oval, cutting the rest off hard (their "only rows ~40 to 212"
is the same thing seen with a small model). Measured with a picture of rulers (WINDOW below). The optional frame
(settings frame, frame_rim, frame_width) is an opaque ring on its own screen-facing bone, just in front of the
sprites, whose inside edge sits frame_width pixels inside that oval, so the edge looks drawn rather than cut and
the sprites walk in and out from behind it. The preview draws the cut (grey) and the frame too.
"""
import json
import math
import os
import struct
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
PYCGFX = os.path.join(HERE, "bin", "pycgfx")
# pycgfx's libraries (gltflib, pillow), installed with pip install --target tools/bin/pylibs: the devkitPro shell
# that runs make doesn't see Python's per-user packages.
if os.path.isdir(os.path.join(HERE, "bin", "pylibs")):
    sys.path.insert(0, os.path.join(HERE, "bin", "pylibs"))

from PIL import Image  # noqa: E402

CAM_Z = 44.786
CAM_Y = 1.0
TAN_HALF = math.tan(0.523599 / 2)
SCREEN_W, SCREEN_H = 400, 240
LIMIT = 0x80000          # the HOME Menu's banner CGFX limit (512 KB)
SPIN = 10.0              # the HOME Menu turns every banner once per 10 s (see the docstring)
# The HOME Menu shows a 3D banner only inside an oval and cuts everything outside it off hard. Measured on the
# user's old 3DS (2026-12-07, a picture of rulers): centre column 200, row 130 (10 below the screen's middle),
# 190 screen pixels to either side and 100 up and down (to about +-5).
WINDOW = (200.0, 130.0, 190.0, 100.0)    # centre x, centre y, half width, half height (screen pixels)
FORMATS = {"RGB565": (5, 6, 5, 0), "RGBA5551": (5, 5, 5, 1), "RGBA4": (4, 4, 4, 4)}


def fail(msg):
    print("banner3d: " + msg, file=sys.stderr)
    sys.exit(1)


def read_settings(path):
    s = {"back": "", "sprite": "", "back_pixel": "2", "sprite_pixel": "2", "feet": "200", "speed": "40", "spacing": "none",
         "direction": "left", "pop": "4", "back_format": "RGB565", "sprite_format": "RGBA5551",
         "frame": "none", "frame_rim": "", "frame_width": "10"}
    with open(path, encoding="utf-8-sig") as f:
        for line in f:
            line = line.split("#", 1)[0].strip()
            if not line:
                continue
            if "=" not in line:
                fail(f"{path}: a line without '=': {line}")
            k, v = (x.strip() for x in line.split("=", 1))
            if k not in s:
                fail(f"{path}: unknown setting '{k}'")
            s[k] = v
    for k in ("back", "sprite"):
        if not s[k]:
            fail(f"{path}: '{k} =' is missing")
    for k in ("back_format", "sprite_format"):
        s[k] = s[k].upper()
        if s[k] not in FORMATS:
            fail(f"{path}: {k} must be one of {', '.join(FORMATS)}")
    if s["direction"] not in ("left", "right"):
        fail(f"{path}: direction must be left or right")
    s["frame_rgb"] = None if s["frame"].lower() == "none" else colour(path, "frame", s["frame"])
    s["rim_rgb"] = colour(path, "frame_rim", s["frame_rim"]) if s["frame_rim"] else None
    try:
        s["frame_px"] = float(s["frame_width"])
    except ValueError:
        fail(f"{path}: frame_width must be a number of screen pixels")
    if not 2 <= s["frame_px"] <= 60:
        fail(f"{path}: frame_width must be 2 to 60 screen pixels")
    return s


def colour(path, key, v):
    v = v.lstrip("#")
    if len(v) != 6:
        fail(f"{path}: {key} must be a colour, 6 hex digits RRGGBB (or none)")
    try:
        return tuple(int(v[i:i + 2], 16) for i in (0, 2, 4))
    except ValueError:
        fail(f"{path}: {key} must be a colour, 6 hex digits RRGGBB (or none)")


def in_window(x, y, inset=0.0):
    """Whether screen pixel (x, y) is inside the HOME Menu's oval, shrunk by inset pixels."""
    cx, cy, a, b = WINDOW
    return ((x - cx) / (a - inset)) ** 2 + ((y - cy) / (b - inset)) ** 2 <= 1


def ppu(z):
    """Screen pixels per unit at depth z."""
    return (SCREEN_H / 2) / ((CAM_Z - z) * TAN_HALF)


def pow2(n):
    p = 8
    while p < n:
        p *= 2
    return p


def quantize(im, fmt):
    """The picture as the 3DS will show it in that texture format (for the preview)."""
    bits = FORMATS[fmt]
    px = im.load()
    out = im.copy()
    po = out.load()
    for y in range(im.height):
        for x in range(im.width):
            c = px[x, y]
            q = []
            for i in range(4):
                b = bits[i]
                if i == 3 and b == 0:
                    q.append(255)
                elif b == 0:
                    q.append(0)
                else:
                    v = c[i] >> (8 - b)
                    q.append((v * 255) // ((1 << b) - 1))
            po[x, y] = tuple(q)
    return out


class Scene:
    def __init__(self, s):
        self.s = s
        back = Image.open(s["back"]).convert("RGBA")
        bp = float(s["back_pixel"])
        # The background is drawn at back_pixel screen pixels per picture pixel, centred.
        self.back_size = (back.width, back.height)
        if back.width * bp < SCREEN_W - 0.5 or back.height * bp < SCREEN_H - 0.5:
            fail(f"{s['back']} ({back.width} x {back.height}) times back_pixel {bp:g} doesn't cover the "
                 f"{SCREEN_W} x {SCREEN_H} screen")
        tw, th = pow2(back.width), pow2(back.height)
        if tw > 256 or th > 256:
            fail(f"{s['back']} is too big: textures can be at most 256 pixels a side "
                 "(for a whole-screen picture use 200 x 120 and back_pixel = 2)")
        # Centre it in a power-of-two texture and repeat its edge pixels outwards: with the 3D slider up each eye
        # sees a little past the screen's edges, and there it finds the picture going on instead of a gap.
        tex = Image.new("RGBA", (tw, th))
        ox, oy = (tw - back.width) // 2, (th - back.height) // 2
        for y in range(th):
            for x in range(tw):
                sx = min(max(x - ox, 0), back.width - 1)
                sy = min(max(y - oy, 0), back.height - 1)
                tex.putpixel((x, y), back.getpixel((sx, sy)))
        self.back_tex = tex
        self.back_img = back
        u = bp / ppu(0)                                   # units per texture pixel
        # (x left, y bottom, width, height): the picture's centre lands on the screen's centre
        cx_off = (ox + back.width / 2) - tw / 2           # the picture's centre, from the texture's centre
        cy_off = (oy + back.height / 2) - th / 2          # (in pixels, y down)
        self.back_quad = (-(tw / 2 + cx_off) * u, CAM_Y - (th / 2 - cy_off) * u, tw * u, th * u)

        spr = Image.open(s["sprite"]).convert("RGBA")
        sw, sh = pow2(spr.width), pow2(spr.height)
        if sw > 256 or sh > 256:
            fail(f"{s['sprite']} is too big: at most 256 pixels a side")
        stex = Image.new("RGBA", (sw, sh))
        stex.paste(spr, ((sw - spr.width) // 2, sh - spr.height))    # bottom centre: the feet stay where they are
        self.spr_img = spr
        self.spr_tex = stex
        self.z = float(s["pop"])
        if not -100 < self.z < CAM_Z - 26.5 - 1:
            fail(f"pop must be less than {CAM_Z - 26.5 - 1:.0f} (the camera's near limit)")
        # The frame: a flat ring half a unit in front of the sprites (they walk in and out from behind it), its
        # inner edge frame_width pixels inside the HOME Menu's oval and its outer edge far past the screen.
        # One small opaque texture: rows 0-3 the rim's colour, rows 4-7 the frame's.
        self.frame_z = self.z + 0.5
        if s["frame_rgb"]:
            rim = s["rim_rgb"] or s["frame_rgb"]
            self.frame_tex = Image.new("RGBA", (8, 8), s["frame_rgb"] + (255,))
            self.frame_tex.paste(Image.new("RGBA", (8, 4), rim + (255,)), (0, 0))
        sp = float(s["sprite_pixel"])
        su = sp / ppu(self.z)
        self.spr_w, self.spr_h = sw * su, sh * su
        feet = float(s["feet"])
        self.spr_y = CAM_Y + (SCREEN_H / 2 - feet) / ppu(self.z)    # the texture's bottom edge
        k = ppu(self.z)
        speed = float(s["speed"])
        if not 5 <= speed <= 400:
            fail("speed must be from 5 to 400 (screen pixels a second)")
        # How far from the screen's centre (screen pixels) a sprite is wholly off the screen, with room for the
        # 3D slider (each eye sees a little past the edges).
        reach = SCREEN_W / 2 + sw * sp / 2 + 24
        spacing = s["spacing"].lower()
        if spacing == "none":
            # One sprite, from just past one edge of the screen to just past the other.
            self.offsets = [0.0]
            travel = 2 * reach
        else:
            # A row, `gap` screen pixels from one sprite's centre to the next, long enough to cover the screen the
            # whole time. A loop (one HOME Menu turn, 10 s) moves the whole row along by a whole number of places,
            # so where it starts again looks exactly like where it ended: it never stops or jumps. The speed is
            # rounded to make that fit. Still one moving node.
            if spacing == "touching":
                box = spr.getchannel("A").point(lambda v: 255 if v >= 128 else 0).getbbox()
                if not box:
                    fail(f"{s['sprite']} is all see-through")
                gap = (box[2] - box[0]) * sp
            else:
                try:
                    gap = float(spacing)
                except ValueError:
                    fail("spacing must be none, touching or a number of screen pixels")
            if gap < 4:
                fail("spacing must be at least 4 screen pixels")
            steps = max(1, round(speed * SPIN / gap))
            travel = steps * gap
            count = steps + 1 + math.ceil(2 * reach / gap)
            if count > 200:
                fail(f"spacing {gap:g} needs {count} sprites; make it bigger")
            self.offsets = [(i - (count - 1) / 2) * gap for i in range(count)]
        sign = -1 if s["direction"] == "left" else 1
        self.x0, self.x1 = -sign * travel / 2 / k, sign * travel / 2 / k
        # The loop is a whole number of HOME Menu turns, so the counter-turn (make_cgfx) lines up with it.
        self.turns = max(1, round(travel / speed / SPIN))
        self.secs = self.turns * SPIN
        self.speed = travel / self.secs

    # ---- glTF ---------------------------------------------------------------------------------------------
    def write_gltf(self, folder):
        buf = bytearray()
        views, accs = [], []

        def add(data, fmt, count, comp, typ, target=None, minmax=None):
            while len(buf) % 4:
                buf.append(0)
            off = len(buf)
            buf.extend(struct.pack("<" + fmt * (len(data)), *data))
            v = {"buffer": 0, "byteOffset": off, "byteLength": len(buf) - off}
            if target:
                v["target"] = target
            views.append(v)
            a = {"bufferView": len(views) - 1, "componentType": comp, "count": count, "type": typ}
            if minmax:
                a["min"], a["max"] = minmax
            accs.append(a)
            return len(accs) - 1

        def quads(rects):
            """One primitive of flat squares (x left, y bottom, width, height), each showing the whole texture."""
            pos, idx = [], []
            for j, (x, y, w, h) in enumerate(rects):
                pos += [x, y, 0, x + w, y, 0, x + w, y + h, 0, x, y + h, 0]
                idx += [4 * j + v for v in (0, 1, 2, 0, 2, 3)]
            nv = 4 * len(rects)
            lo = [min(pos[c::3]) for c in range(3)]
            hi = [max(pos[c::3]) for c in range(3)]
            p = add(pos, "f", nv, 5126, "VEC3", 34962, (lo, hi))
            n = add([0, 0, 1] * nv, "f", nv, 5126, "VEC3", 34962)
            t = add([0, 1, 1, 1, 1, 0, 0, 0] * len(rects), "f", nv, 5126, "VEC2", 34962)  # glTF: v = 0 is the top
            i = add(idx, "H", len(idx), 5123, "SCALAR", 34963)
            return {"attributes": {"POSITION": p, "NORMAL": n, "TEXCOORD_0": t}, "indices": i}

        def rings(z, bands, n=96):
            """One primitive of flat oval bands around the HOME Menu's window, at depth z. Each band is
            (inner half width, inner half height, outer half width, outer half height, v) in screen pixels,
            textured with the colour at row v of its texture."""
            k = ppu(z)
            cx, cy = WINDOW[0], WINDOW[1]
            pos, uv, idx = [], [], []
            for ai, bi, ao, bo, v in bands:
                base = len(pos) // 3
                for i in range(n):
                    t = 2 * math.pi * i / n
                    for a, b in ((ai, bi), (ao, bo)):
                        sx, sy = cx + a * math.cos(t), cy + b * math.sin(t)
                        pos += [(sx - SCREEN_W / 2) / k, CAM_Y + (SCREEN_H / 2 - sy) / k, z]
                        uv += [0.5, v]
                for i in range(n):
                    j = (i + 1) % n
                    i0, o0, i1, o1 = base + 2 * i, base + 2 * i + 1, base + 2 * j, base + 2 * j + 1
                    idx += [i0, o1, o0, i0, i1, o1]   # counter-clockwise as the camera sees it (screen y runs down)
            nv = len(pos) // 3
            lo = [min(pos[c::3]) for c in range(3)]
            hi = [max(pos[c::3]) for c in range(3)]
            p = add(pos, "f", nv, 5126, "VEC3", 34962, (lo, hi))
            nrm = add([0, 0, 1] * nv, "f", nv, 5126, "VEC3", 34962)
            t = add(uv, "f", nv, 5126, "VEC2", 34962)
            i = add(idx, "H", len(idx), 5123, "SCALAR", 34963)
            return {"attributes": {"POSITION": p, "NORMAL": nrm, "TEXCOORD_0": t}, "indices": i}

        back_prim = quads([self.back_quad])
        back_prim["material"] = 0
        k = ppu(self.z)
        spr_prim = quads([(o / k - self.spr_w / 2, self.spr_y, self.spr_w, self.spr_h) for o in self.offsets])
        spr_prim["material"] = 1
        times = add([0.0, self.secs], "f", 2, 5126, "SCALAR", None, ([0.0], [self.secs]))
        moves = add([self.x0, 0, self.z, self.x1, 0, self.z], "f", 2, 5126, "VEC3")
        still = add([0, 0, 0, 1, 0, 0, 0, 1], "f", 2, 5126, "VEC4")
        frame_prim = None
        if self.s["frame_rgb"]:
            fw = self.s["frame_px"]
            rim = min(2.0, fw / 2) if self.s["rim_rgb"] else 0.0
            a, b = WINDOW[2], WINDOW[3]
            bands = [(a - fw + rim, b - fw + rim, 380, 260, 0.75)]      # out to well past the screen's corners
            if rim:
                bands.append((a - fw, b - fw, a - fw + rim, b - fw + rim, 0.25))
            frame_prim = rings(self.frame_z, bands)
            frame_prim["material"] = 2

        self.back_tex.save(os.path.join(folder, "back.png"))
        self.spr_tex.save(os.path.join(folder, "sprite.png"))
        with open(os.path.join(folder, "scene.bin"), "wb") as f:
            f.write(buf)
        nearest = {"magFilter": 9728, "minFilter": 9728, "wrapS": 33071, "wrapT": 33071}
        gltf = {
            "asset": {"version": "2.0"},
            "scene": 0,
            # Laid out like the hardware-tested pokeplatinum-3ds banner (see the docstring): under COMMON, the
            # background on a screen-facing billboard bone at the origin, and the moving row under "autorotate",
            # an empty bone at the origin that make_cgfx turns against the HOME Menu's spin.
            "scenes": [{"nodes": [0]}],
            "nodes": [
                {"name": "COMMON", "children": [1, 2]},
                {"name": "backdrop", "mesh": 0},
                {"name": "autorotate", "children": [3]},
                {"name": "walker", "mesh": 1, "translation": [self.x0, 0, self.z]},
            ],
            "meshes": [{"name": "backdropMesh", "primitives": [back_prim]},
                       {"name": "walkerMesh", "primitives": [spr_prim]}],
            "materials": [
                {"name": "backdropMat", "pbrMetallicRoughness": {"baseColorTexture": {"index": 0},
                                                                 "metallicFactor": 0, "roughnessFactor": 1}},
                {"name": "walkerMat", "alphaMode": "MASK", "alphaCutoff": 0.5,
                 "pbrMetallicRoughness": {"baseColorTexture": {"index": 1}, "metallicFactor": 0,
                                          "roughnessFactor": 1}},
            ],
            "textures": [{"sampler": 0, "source": 0}, {"sampler": 0, "source": 1}],
            "samplers": [nearest],
            "images": [{"name": "backdropTex", "uri": "back.png"}, {"name": "walkerTex", "uri": "sprite.png"}],
            # autorotate's rotation here is a placeholder (identity at both ends); make_cgfx writes its turn.
            "animations": [{"name": "COMMON",
                            "channels": [{"sampler": 0, "target": {"node": 3, "path": "translation"}},
                                         {"sampler": 1, "target": {"node": 2, "path": "rotation"}}],
                            "samplers": [{"input": times, "output": moves, "interpolation": "LINEAR"},
                                         {"input": times, "output": still, "interpolation": "LINEAR"}]}],
            "accessors": accs,
            "bufferViews": views,
            "buffers": [{"byteLength": len(buf), "uri": "scene.bin"}],
        }
        if frame_prim:
            # The frame: a screen-facing billboard at the origin like the background, opaque.
            self.frame_tex.save(os.path.join(folder, "frame.png"))
            gltf["nodes"].append({"name": "frame", "mesh": 2})
            gltf["nodes"][0]["children"].append(len(gltf["nodes"]) - 1)
            gltf["meshes"].append({"name": "frameMesh", "primitives": [frame_prim]})
            gltf["materials"].append({"name": "frameMat", "pbrMetallicRoughness": {
                "baseColorTexture": {"index": 2}, "metallicFactor": 0, "roughnessFactor": 1}})
            gltf["textures"].append({"sampler": 0, "source": 2})
            gltf["images"].append({"name": "frameTex", "uri": "frame.png"})
        path = os.path.join(folder, "scene.gltf")
        with open(path, "w") as f:
            json.dump(gltf, f, indent=1)
        return path

    # ---- CGFX ---------------------------------------------------------------------------------------------
    def make_cgfx(self, out):
        if not os.path.isfile(os.path.join(PYCGFX, "main.py")):
            fail(f"pycgfx isn't in {PYCGFX} (see the workspace CLAUDE.md)")
        sys.path.insert(0, PYCGFX)
        import main as pycgfx                     # pycgfx's main.py; it imports its cgfx/ package
        from cgfx import swizzler
        from cgfx.txob import TextureFormat
        from cgfx.sobj import BillboardMode
        from cgfx.mtob import ConstantColorSource, MTOBFlag
        from cgfx.canm import (FloatAnimationCurve, FloatSegment, InterpolationType, QuantizationType,
                               RepeatMethod, StepLinear64Key)

        with tempfile.TemporaryDirectory() as tmp:
            gltf = pycgfx.gltflib.GLTF.load(self.write_gltf(tmp), load_file_resources=True)
            cgfx = pycgfx.convert_gltf(gltf)

            for name in cgfx.data.models:
                cmdl = cgfx.data.models[name]
                bones = cmdl.skeleton.bones.dict
                if hasattr(bones, "regenerate"):  # CBC's fix 3 (a no-op without BLEND materials, kept to be safe)
                    bones.regenerate()
                skel = cmdl.skeleton.bones
                framed = bool(self.s["frame_rgb"])
                for b in ("backdrop", "autorotate", "walker") + (("frame",) if framed else ()):
                    if b not in skel:
                        fail(f"pycgfx made no bone named '{b}'")
                # The background (and the frame) face the screen whatever the spin does (pokeplatinum-3ds's
                # portal and logo).
                skel["backdrop"].billboard_mode = BillboardMode.Screen
                if framed:
                    skel["frame"].billboard_mode = BillboardMode.Screen
                print("banner3d: bones " + ", ".join(
                    f"{b}{' (billboard)' if skel[b].billboard_mode == BillboardMode.Screen else ''}" for b in skel))
                # Unlit materials, exactly as pokeplatinum-3ds (tested): no fragment lighting, stage 0 = texture x
                # the material's diffuse colour (white), the other stages pass that on.
                for m in cmdl.materials:
                    mat = cmdl.materials[m]
                    mat.flags = MTOBFlag(0)
                    st = mat.fragment_shader.texture_combiners[0]
                    st.constant = ConstantColorSource.Diffuse
                    st.src_rgb = st.src_alpha = 0x0E3
                    st.combine_rgb = st.combine_alpha = 1
                    for st in mat.fragment_shader.texture_combiners[1:]:
                        st.src_rgb = st.src_alpha = 0x00F
                        st.combine_rgb = st.combine_alpha = 0
            if list(cgfx.data.material_animations):
                fail("material animations aren't safe in a HOME Menu banner (pokeplatinum-3ds)")
            # autorotate turns once per HOME Menu turn the other way (pokeplatinum-3ds's curve, like Pokemon Y's
            # y_autorotate bone), so the row under it stays still while the HOME Menu spins the model.
            for an in cgfx.data.skeletal_animations:
                anim = cgfx.data.skeletal_animations[an]
                anim.looping = True
                if "autorotate" not in anim.member_animations_data:
                    fail("pycgfx left autorotate out of the animation")
                bone = anim.member_animations_data["autorotate"]
                frames = float(anim.frame_size)
                bone.rot_x = bone.rot_z = None
                bone.scale_x = bone.scale_y = bone.scale_z = None
                bone.pos_x = bone.pos_y = bone.pos_z = None
                curve, seg = FloatAnimationCurve(), FloatSegment()
                curve.start_frame, curve.end_frame = 0.0, frames
                curve.pre_repeat_method = curve.post_repeat_method = RepeatMethod.Repeat
                seg.start_frame, seg.end_frame = 0.0, frames
                seg.interpolation, seg.quantization = InterpolationType.Linear, QuantizationType.StepLinear64
                seg.keys = [StepLinear64Key(0.0, 0.0), StepLinear64Key(frames, 2 * math.pi * self.turns)]
                curve.segments.append(seg)
                bone.rot_y = curve
            texs = [("backdropTex", self.back_tex, self.s["back_format"]),
                    ("walkerTex", self.spr_tex, self.s["sprite_format"])]
            if self.s["frame_rgb"]:
                texs.append(("frameTex", self.frame_tex, "RGB565"))
            for name, im, fmt in texs:
                txob = cgfx.data.textures[name]
                txob.hw_format = TextureFormat[fmt]
                txob.pixel_based_image.data = swizzler.swizzle(
                    im.transpose(Image.Transpose.FLIP_TOP_BOTTOM).convert("RGBA"), TextureFormat[fmt])
            data = pycgfx.write(cgfx)
        if len(data) > LIMIT:
            fail(f"the banner is {len(data)} bytes; the HOME Menu takes at most {LIMIT}")
        with open(out, "wb") as f:
            f.write(data)
        print(f"banner3d: wrote {out} ({len(data) // 1024} KB, {len(self.offsets)} sprite(s), "
              f"loop {self.secs:.2f} s, {self.speed:.1f} screen pixels a second)")

    # ---- preview ------------------------------------------------------------------------------------------
    def preview(self, out):
        """A GIF of the top screen as the banner camera shows it (2x size), with the textures' colour depth."""
        bp = float(self.s["back_pixel"])
        back = quantize(self.back_img, self.s["back_format"])
        bw, bh = round(back.width * bp), round(back.height * bp)
        back = back.resize((bw, bh), Image.NEAREST)
        sp = float(self.s["sprite_pixel"])
        spr = quantize(self.spr_img, self.s["sprite_format"])
        a = spr.getchannel("A").point(lambda v: 255 if v >= 128 else 0)
        spr.putalpha(a)
        spr = spr.resize((round(spr.width * sp), round(spr.height * sp)), Image.NEAREST)
        k = ppu(self.z)
        feet = float(self.s["feet"])
        # What lies over everything: the frame, if any, and the HOME Menu's oval cut (grey outside it here; on the
        # 3DS the HOME Menu's own background shows there).
        cover = Image.new("RGBA", (SCREEN_W, SCREEN_H), (0, 0, 0, 0))
        fw = self.s["frame_px"]
        rim = min(2.0, fw / 2) if self.s["rim_rgb"] else 0.0
        for y in range(SCREEN_H):
            for x in range(SCREEN_W):
                px, py = x + 0.5, y + 0.5
                if not in_window(px, py):
                    cover.putpixel((x, y), (150, 150, 150, 255))
                elif self.s["frame_rgb"] and not in_window(px, py, fw - rim):
                    cover.putpixel((x, y), self.s["frame_rgb"] + (255,))
                elif self.s["frame_rgb"] and rim and not in_window(px, py, fw):
                    cover.putpixel((x, y), self.s["rim_rgb"] + (255,))
        frames = []
        n = max(2, round(self.secs * 25))
        for i in range(n):
            t = self.secs * i / n
            x = self.x0 + (self.x1 - self.x0) * t / self.secs
            scr = Image.new("RGBA", (SCREEN_W, SCREEN_H), (0, 0, 0, 255))
            scr.paste(back, ((SCREEN_W - bw) // 2, (SCREEN_H - bh) // 2))
            for off in self.offsets:
                cx = SCREEN_W / 2 + x * k + off
                if -spr.width < cx < SCREEN_W + spr.width:
                    scr.alpha_composite(spr, (round(cx - spr.width / 2), round(feet - spr.height)))
            scr.alpha_composite(cover)
            frames.append(scr.convert("RGB").resize((SCREEN_W * 2, SCREEN_H * 2), Image.NEAREST))
        frames[0].save(out, save_all=True, append_images=frames[1:], duration=40, loop=0, optimize=False)
        print(f"banner3d: wrote {out}")


def main():
    args = sys.argv[1:]
    prev = None
    if "--preview" in args:
        i = args.index("--preview")
        if i + 1 >= len(args):
            fail("--preview needs a .gif path")
        prev = args[i + 1]
        del args[i:i + 2]
    if len(args) != 2:
        fail("usage: banner3d.py SETTINGS.txt OUT.cgfx [--preview OUT.gif]")
    scene = Scene(read_settings(args[0]))
    if args[1] != "-":
        scene.make_cgfx(args[1])
    if prev:
        scene.preview(prev)


if __name__ == "__main__":
    main()
