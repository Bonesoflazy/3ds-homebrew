# Shrinks videos for I Just Hit My Head: python make_video.py VIDEO [VIDEO...] (or drop them on make_video.bat).
# Settings in make_video.txt next to this file. Needs ffmpeg (and ffprobe) on the PATH; only Python's standard library.
#
# Writes romfs/video/NAME.ijv and, with sound, romfs/audio/video/NAME.ogg. The .ijv format (video.c reads it; the
# Dream Maker's dream_view.js too):
#   "IJV1"                      4 bytes
#   u16 width, u16 height       little-endian; at most 256 x 128
#   u8  fps, u8 colours         1..30, 2..16
#   u16 frames
#   u32 0                       (reserved)
#   colours x (r, g, b)         the palette, darkest first
#   frames x { u32 size; size bytes of tokens }
# Tokens describe the frame's pixels left to right, top to bottom, against the frame before (the first frame against
# a frame of colour 0):
#   0x00-0x7F  n + 1 pixels unchanged
#   0x80-0xBF  n + 1 pixels of one colour, given in the next byte
#   0xC0-0xFF  n + 1 pixels follow, two to a byte (the first in the high half)
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
APP = os.path.dirname(HERE)
VIDEO_DIR = os.path.join(APP, "romfs", "video")
SOUND_DIR = os.path.join(APP, "romfs", "audio", "video")


def read_settings():
    s = {"width": "100", "height": "60", "fps": "10", "colours": "16", "seconds": "8", "start": "0",
         "dither": "none", "contrast": "1", "saturation": "1", "keep": "0", "sound": "on", "sound_quality": "0"}
    path = os.path.join(HERE, "make_video.txt")
    if os.path.exists(path):
        with open(path, encoding="utf-8-sig") as f:
            for line in f:
                line = line.split("#", 1)[0].strip()
                if "=" in line:
                    k, v = (x.strip() for x in line.split("=", 1))
                    s[k] = v
    def num(k, lo, hi, kind=int):
        try:
            v = kind(s[k])
        except ValueError:
            sys.exit(f"make_video.txt: {k} must be a number")
        return min(max(v, lo), hi)
    return {
        "w": num("width", 8, 256), "h": num("height", 8, 128), "fps": num("fps", 1, 30),
        "colours": num("colours", 2, 16), "seconds": num("seconds", 0.5, 120, float),
        "start": num("start", 0, 36000, float), "dither": s["dither"] if s["dither"] in ("none", "bayer", "sierra") else "none",
        "contrast": num("contrast", 0.2, 3, float), "saturation": num("saturation", 0, 3, float),
        "keep": num("keep", 0, 255, float),
        "sound": s["sound"] != "off", "quality": num("sound_quality", -1, 4, float),
    }


def clean_name(path):
    n = re.sub(r"[^a-z0-9_-]+", "_", os.path.splitext(os.path.basename(path))[0].lower()).strip("_")
    return (n or "video")[:23]


def run(args, **kw):
    r = subprocess.run(args, capture_output=True, **kw)
    if r.returncode:
        sys.exit("ffmpeg failed:\n" + r.stderr.decode(errors="replace")[-1500:])
    return r.stdout


def encode_frame(cur, prev):
    out = bytearray()
    n, i = len(cur), 0
    while i < n:
        if cur[i] == prev[i]:                       # unchanged pixels
            j = i
            while j < n and j - i < 128 and cur[j] == prev[j]:
                j += 1
            out.append(j - i - 1)
            i = j
            continue
        j = i                                        # a run of one colour (worth it from 3 pixels)
        while j < n and j - i < 64 and cur[j] == cur[i]:
            j += 1
        if j - i >= 3:
            out += bytes((0x80 | (j - i - 1), cur[i]))
            i = j
            continue
        j = i                                        # loose pixels, up to the next unchanged pair or run of 3
        while j < n and j - i < 64:
            if j + 1 < n and cur[j] == prev[j] and cur[j + 1] == prev[j + 1]:
                break
            if j + 2 < n and cur[j] == cur[j + 1] == cur[j + 2]:
                break
            j += 1
        if j == i:
            j = i + 1
        px = cur[i:j]
        out.append(0xC0 | (len(px) - 1))
        for k in range(0, len(px), 2):
            out.append((px[k] << 4) | (px[k + 1] if k + 1 < len(px) else 0))
        i = j
    return bytes(out)


def make(path, cfg):
    if not shutil.which("ffmpeg"):
        sys.exit("ffmpeg isn't installed (or isn't on the PATH)")
    name = clean_name(path)
    w, h = cfg["w"], cfg["h"]
    cut = ["-ss", str(cfg["start"]), "-t", str(cfg["seconds"]), "-i", path]
    look = (f"fps={cfg['fps']},scale={w}:{h}:force_original_aspect_ratio=increase:flags=area,crop={w}:{h},"
            f"eq=contrast={cfg['contrast']}:saturation={cfg['saturation']}")
    with tempfile.TemporaryDirectory() as tmp:
        pal = os.path.join(tmp, "pal.png")
        run(["ffmpeg", "-y", "-v", "error"] + cut +
            ["-vf", f"{look},palettegen=max_colors={cfg['colours']}:stats_mode=full:reserve_transparent=0", pal])
        raw = run(["ffmpeg", "-v", "error"] + cut + ["-i", pal, "-lavfi",
                   f"[0:v]{look}[x];[x][1:v]paletteuse=dither={cfg['dither']}", "-f", "rawvideo", "-pix_fmt", "rgb24", "-"])
    size = w * h * 3
    frames = [raw[k:k + size] for k in range(0, len(raw) - size + 1, size)]
    if not frames:
        sys.exit(f"{os.path.basename(path)}: no pictures in it")
    if len(frames) > 65535:
        frames = frames[:65535]
    # The palette: every colour the frames use, darkest first.
    seen = set()
    for f in frames:
        for k in range(0, size, 3):
            seen.add(f[k:k + 3])
    pal = sorted(seen, key=lambda c: 0.3 * c[0] + 0.59 * c[1] + 0.11 * c[2])
    if len(pal) > 16:
        sys.exit("more than 16 colours came out (ffmpeg's palette): try fewer colours")
    index = {c: i for i, c in enumerate(pal)}
    data = bytearray(b"IJV1" + struct.pack("<HHBBHI", w, h, cfg["fps"], len(pal), len(frames), 0))
    for c in pal:
        data += c
    # `keep`: a pixel whose new colour is within this distance (RGB, 0..441) of the one on screen stays as it was.
    # Grain, flicker and slow light changes then cost nothing, and things smear a little: the clip gets far smaller.
    close = [[sum((a - b) ** 2 for a, b in zip(p, q)) <= cfg["keep"] ** 2 for q in pal] for p in pal]
    shown = bytes(w * h)
    for n, f in enumerate(frames):
        cur = bytes(index[f[k:k + 3]] for k in range(0, size, 3))
        if n:                                        # the first frame is whole
            cur = bytes(s if close[c][s] else c for c, s in zip(cur, shown))
        tokens = encode_frame(cur, shown)
        data += struct.pack("<I", len(tokens)) + tokens
        shown = cur
    os.makedirs(VIDEO_DIR, exist_ok=True)
    out = os.path.join(VIDEO_DIR, name + ".ijv")
    with open(out, "wb") as f:
        f.write(data)
    line = f"{name}: {len(frames)} frames, {w} x {h}, {len(pal)} colours, {len(data) / 1024:.1f} KB"

    snd = os.path.join(SOUND_DIR, name + ".ogg")
    has_audio = cfg["sound"] and shutil.which("ffprobe") and subprocess.run(
        ["ffprobe", "-v", "error", "-select_streams", "a", "-show_entries", "stream=index", "-of", "csv=p=0", path],
        capture_output=True).stdout.strip()
    if has_audio:
        os.makedirs(SOUND_DIR, exist_ok=True)
        run(["ffmpeg", "-y", "-v", "error"] + cut + ["-vn", "-ac", "1", "-ar", "22050", "-c:a", "libvorbis",
                                                     "-q:a", str(cfg["quality"]), snd])
        line += f", sound {os.path.getsize(snd) / 1024:.1f} KB"
    elif os.path.exists(snd):
        os.remove(snd)                               # a silent remake shouldn't keep an old clip's sound
    print(line)
    return out


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit("Drop video files on make_video.bat (or: python make_video.py VIDEO...)")
    cfg = read_settings()
    for p in sys.argv[1:]:
        make(p, cfg)
