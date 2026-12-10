# Claude's placeholder clip for I Just Hit My Head (2026-12-09): looking straight up at a ceiling fan turning under a
# bare bulb, in a dim room, held by an unsteady hand; the bulb dips now and then. 8 seconds with a motor hum. Drawn
# here frame by frame (nothing filmed), made into an MP4 with ffmpeg, then shrunk by make_video.py like any video:
# romfs/video/fan.ijv and romfs/audio/video/fan.ogg. Rerunning it makes the same clip (fixed random seed).
# Needs Python with Pillow (the workspace's tools/bin/pylibs) and ffmpeg.
import math
import os
import random
import struct
import subprocess
import sys
import tempfile
import wave

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "..", "tools", "bin", "pylibs"))
from PIL import Image, ImageDraw, ImageFilter  # noqa: E402
import make_video  # noqa: E402

W, H, FPS, SECONDS = 200, 120, 24, 8.0
PAD = 12                    # drawn bigger, then cut out at a shaky offset
RW, RH = W + 2 * PAD, H + 2 * PAD
CX, CY = RW / 2, RH / 2
REV = 1.3                   # turns a second


def ceiling():
    rnd = random.Random(7)
    img = Image.new("RGB", (RW, RH))
    px = img.load()
    for y in range(RH):
        for x in range(RW):
            d2 = (x - CX) ** 2 + (y - CY) ** 2
            light = 1.0 / (1.0 + d2 / 900.0) + 0.08
            plaster = 0.92 + 0.08 * rnd.random()
            if (x * 7 + y * 3) % 53 == 0:         # a crack
                plaster *= 0.8
            px[x, y] = tuple(int(min(255, c * light * plaster)) for c in (205, 186, 160))
    return img.filter(ImageFilter.SMOOTH)


def blade(draw, angle, lit):
    pts = []
    for (r, w) in ((9, 4), (78, 10), (82, 0), (78, -10), (9, -4)):
        a = angle + math.atan2(w, r)
        d = math.hypot(r, w)
        pts.append((CX + math.cos(a) * d, CY + math.sin(a) * d))
    draw.polygon(pts, fill=tuple(int(c * lit) for c in (58, 40, 28)))


def frames():
    base = ceiling()
    rnd = random.Random(11)
    n = int(SECONDS * FPS)
    for f in range(n):
        t = f / FPS
        img = base.copy()
        draw = ImageDraw.Draw(img)
        dip = 0.55 if (t % 2.7) < 0.12 or 5.0 < t < 5.08 else 1.0
        a0 = t * REV * 2 * math.pi
        for k in range(4):
            blade(draw, a0 + k * math.pi / 2, 0.9 + 0.1 * math.sin(a0 * 3))
        draw.ellipse((CX - 9, CY - 9, CX + 9, CY + 9), fill=(70, 52, 38))            # the motor
        g = int(235 * dip)
        draw.ellipse((CX - 5, CY - 5, CX + 5, CY + 5), fill=(255, g, int(g * 0.8)))   # the bulb
        sway = math.sin(t * 2.1) * 5                                                 # the pull chain
        draw.line((CX + 2, CY + 4, CX + 2 + sway, CY + 22), fill=(150, 140, 120), width=1)
        if dip < 1.0:
            img = Image.eval(img, lambda v: int(v * 0.6))
        ox = PAD + 6 * math.sin(t * 0.9) + 2 * math.sin(t * 3.7)
        oy = PAD + 5 * math.sin(t * 1.3 + 1) + 2 * math.sin(t * 4.1)
        img = img.crop((int(ox), int(oy), int(ox) + W, int(oy) + H))
        px = img.load()
        for _ in range(400):                                                         # film grain
            x, y = rnd.randrange(W), rnd.randrange(H)
            v = rnd.choice((-30, 30))
            px[x, y] = tuple(max(0, min(255, c + v)) for c in px[x, y])
        yield img.tobytes()


def hum(path):
    rate, n = 22050, int(SECONDS * 22050)
    rnd = random.Random(3)
    low = 0.0
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(rate)
        out = bytearray()
        for i in range(n):
            t = i / rate
            low += (rnd.uniform(-1, 1) - low) * 0.02          # air: softened noise
            s = 0.22 * math.sin(2 * math.pi * 60 * t) + 0.08 * math.sin(2 * math.pi * 120 * t) + 0.5 * low
            ph = (t * REV) % 1.0                              # a faint tick once a turn
            if ph < 0.004:
                s += 0.3 * math.sin(2 * math.pi * 1800 * t)
            out += struct.pack("<h", int(max(-1, min(1, s * 0.8)) * 32767))
        w.writeframes(bytes(out))


def main():
    with tempfile.TemporaryDirectory() as tmp:
        snd = os.path.join(tmp, "hum.wav")
        hum(snd)
        mp4 = os.path.join(tmp, "fan.mp4")
        p = subprocess.Popen(["ffmpeg", "-y", "-v", "error", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", f"{W}x{H}",
                              "-r", str(FPS), "-i", "-", "-i", snd, "-c:v", "libx264", "-pix_fmt", "yuv420p", "-crf", "16",
                              "-c:a", "aac", "-shortest", mp4], stdin=subprocess.PIPE)
        for fr in frames():
            p.stdin.write(fr)
        p.stdin.close()
        if p.wait():
            sys.exit("ffmpeg failed")
        make_video.make(mp4, make_video.read_settings())


if __name__ == "__main__":
    main()
