# Draws Crappy Crafty's original block pictures (gfx/blocks/*.png, 16x16), HUD pictures (gfx/ui/*.png) and the
# HOME Menu icon and banner (meta/). Everything is generated from fixed seeds, so running it again gives the
# same pictures; paint over any of them by hand afterwards if you like (then don't run this again, or remove
# that picture's line below first).
#
# Run from Git Bash:  powershell -ExecutionPolicy Bypass -File tools/make_textures.ps1
# Style: soft, painterly 16x16 pictures: a base colour, broad tileable value noise (no harsh per-pixel noise),
# a few deliberate details (cracks, seams, grain), and dark outlines only where things meet.

param([string]$Only = "")

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
Add-Type -AssemblyName System.Drawing

$code = @'
using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.IO;

public static class Tex
{
    public static string Root;

    // ---- helpers -------------------------------------------------------------------------------------
    public static double H(int x, int y, int s)
    {
        unchecked {
            uint h = (uint)(x * 374761393 + y * 668265263 + s * 1442695041);
            h = (h ^ (h >> 13)) * 1274126177u;
            h ^= h >> 16;
            return (h & 0xFFFFFF) / 16777216.0;
        }
    }
    static int Mod(int a, int m) { int r = a % m; return r < 0 ? r + m : r; }
    static double Fade(double t) { return t * t * (3 - 2 * t); }
    // Value noise that repeats every `period` cells (so 16 / cellsize must divide evenly: tiles seamlessly).
    public static double VN(double x, double y, int period, int s)
    {
        int x0 = (int)Math.Floor(x), y0 = (int)Math.Floor(y);
        double fx = Fade(x - x0), fy = Fade(y - y0);
        double a = H(Mod(x0, period), Mod(y0, period), s), b = H(Mod(x0 + 1, period), Mod(y0, period), s);
        double c = H(Mod(x0, period), Mod(y0 + 1, period), s), d = H(Mod(x0 + 1, period), Mod(y0 + 1, period), s);
        return (a * (1 - fx) + b * fx) * (1 - fy) + (c * (1 - fx) + d * fx) * fy;
    }
    // Two octaves of tileable noise over a 16-pixel tile: about 0..1.
    public static double N(int x, int y, int s)
    {
        return VN(x / 4.0, y / 4.0, 4, s) * 0.65 + VN(x / 2.0, y / 2.0, 8, s + 99) * 0.35;
    }
    public static Color C(int rgb) { return Color.FromArgb(255, (rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255); }
    public static Color Mix(Color a, Color b, double t)
    {
        t = Math.Max(0, Math.Min(1, t));
        return Color.FromArgb((int)(a.A + (b.A - a.A) * t), (int)(a.R + (b.R - a.R) * t), (int)(a.G + (b.G - a.G) * t), (int)(a.B + (b.B - a.B) * t));
    }
    public static Color Mul(Color c, double f)
    {
        return Color.FromArgb(c.A, Clamp(c.R * f), Clamp(c.G * f), Clamp(c.B * f));
    }
    public static Color Alpha(Color c, int a) { return Color.FromArgb(a, c.R, c.G, c.B); }
    static int Clamp(double v) { return (int)Math.Max(0, Math.Min(255, Math.Round(v))); }
    public static Bitmap New(int w, int h)
    {
        Bitmap b = new Bitmap(w, h, PixelFormat.Format32bppArgb);
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) b.SetPixel(x, y, Color.Transparent);
        return b;
    }
    public static void Save(Bitmap b, string rel)
    {
        string p = Path.Combine(Root, rel);
        Directory.CreateDirectory(Path.GetDirectoryName(p));
        b.Save(p, ImageFormat.Png);
        b.Dispose();
    }
    // A shaded fill: base colour, brighter/darker by noise.
    static Bitmap Fill(int baseRgb, double amount, int seed)
    {
        Bitmap b = New(16, 16);
        Color c = C(baseRgb);
        for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++)
            b.SetPixel(x, y, Mul(c, 1 + (N(x, y, seed) - 0.5) * 2 * amount));
        return b;
    }
    // Voronoi cells on a torus: nearest and second-nearest distance and the cell's id.
    static void Cells(int x, int y, int n, int seed, out double d1, out double d2, out int id)
    {
        d1 = 1e9; d2 = 1e9; id = 0;
        for (int i = 0; i < n; i++) {
            double px = H(i, 1, seed) * 16, py = H(i, 2, seed) * 16;
            for (int ox = -16; ox <= 16; ox += 16) for (int oy = -16; oy <= 16; oy += 16) {
                double dx = x + 0.5 - (px + ox), dy = y + 0.5 - (py + oy);
                double d = Math.Sqrt(dx * dx + dy * dy);
                if (d < d1) { d2 = d1; d1 = d; id = i; } else if (d < d2) d2 = d;
            }
        }
    }

    // ---- stone and earth ------------------------------------------------------------------------------
    public static Bitmap Stone(int baseRgb, int seed)
    {
        // Cool grey with soft diagonal strata and a couple of hairline cracks.
        Bitmap b = New(16, 16);
        Color c = C(baseRgb);
        for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
            double strata = Math.Sin((x + y * 2 + N(x, y, seed) * 6) * Math.PI / 4) * 0.05;
            b.SetPixel(x, y, Mul(c, 1 + (N(x, y, seed) - 0.5) * 0.28 + strata));
        }
        Color crack = Mul(c, 0.72);
        for (int k = 0; k < 2; k++) {
            int x = (int)(H(k, 7, seed) * 16), y = (int)(H(k, 8, seed) * 16);
            for (int i = 0; i < 5; i++) {
                b.SetPixel(Mod(x, 16), Mod(y, 16), crack);
                x += H(k, i, seed + 3) < 0.5 ? 1 : 0; y += 1;
                if (H(k, i, seed + 4) < 0.3) x--;
            }
        }
        return b;
    }
    public static Bitmap Soil(int seed)
    {
        Bitmap b = Fill(0x7A5436, 0.16, seed);
        for (int i = 0; i < 7; i++) {   // little pebbles and roots
            int x = (int)(H(i, 1, seed) * 16), y = (int)(H(i, 2, seed) * 16);
            b.SetPixel(x, y, i % 3 == 0 ? C(0x9C7B5A) : C(0x5B3C25));
        }
        return b;
    }
    public static Bitmap Rubble(int seed)
    {
        // Rounded stones packed together with dark gaps between them.
        Bitmap b = New(16, 16);
        for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
            double d1, d2; int id;
            Cells(x, y, 9, seed, out d1, out d2, out id);
            double edge = d2 - d1;
            Color stone = Mul(C(0x868A92), 0.82 + H(id, 5, seed) * 0.3);
            stone = Mul(stone, 1 + (0.6 - d1 / 6.0) * 0.25);
            b.SetPixel(x, y, edge < 1.0 ? C(0x45474D) : stone);
        }
        return b;
    }
    public static Bitmap Cinderstone(int seed)
    {
        // Glassy dark rock, cooled lava: a near-black violet with big faceted cells, lighter rims and a few ember glints.
        Bitmap b = New(16, 16);
        for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
            double d1, d2; int id;
            Cells(x, y, 6, seed, out d1, out d2, out id);
            Color c = Mul(C(0x231C2C), 0.8 + H(id, 3, seed) * 0.5 + (N(x, y, seed) - 0.5) * 0.3);
            if (d2 - d1 < 0.8) c = C(0x463B57);
            else if (d1 < 1.2 && H(id, 7, seed) < 0.5) c = Mix(c, C(0x5A4C70), 0.5);
            b.SetPixel(x, y, c);
        }
        for (int i = 0; i < 3; i++) b.SetPixel((int)(H(i, 11, seed) * 16), (int)(H(i, 12, seed) * 16), C(0xB0563A));
        return b;
    }
    public static Bitmap MossyRubble(int seed)
    {
        // Rubble with moss creeping over it from the top: soft green patches, mostly on the stones' upper sides.
        Bitmap b = Rubble(seed);
        for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
            double m = N(x * 2, y * 2, seed + 9) + (8 - y) * 0.03 + H(x, y, seed + 3) * 0.25;
            if (m < 0.62) continue;
            Color s = b.GetPixel(x, y);
            bool gap = s.R < 80;
            Color moss = Mul(C(0x5F7F3A), 0.8 + H(x, y, seed + 4) * 0.35);
            b.SetPixel(x, y, gap ? Mul(moss, 0.6) : Mix(s, moss, 0.75));
        }
        return b;
    }
    public static Bitmap WeatheredPlanks(int seed)
    {
        // Old boards gone grey: the planks pattern drained of colour, with cracks and a missing peg.
        Bitmap b = Planks(seed);
        for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
            Color c = b.GetPixel(x, y);
            int grey = (c.R * 3 + c.G * 5 + c.B * 2) / 10;
            Color g = Color.FromArgb(255, Math.Min(255, grey + 4), grey, Math.Max(0, grey - 8));
            b.SetPixel(x, y, Mul(Mix(c, g, 0.7), 0.82 + H(x / 3, y / 5, seed) * 0.12));
        }
        Color crack = C(0x3E3A34);
        for (int i = 0; i < 3; i++) {
            int x = 1 + (int)(H(i, 7, seed) * 13), y = (int)(H(i, 8, seed) * 10);
            for (int k = 0; k < 4 + (int)(H(i, 9, seed) * 4); k++) b.SetPixel(x, Math.Min(15, y + k), crack);
        }
        return b;
    }
    public static Bitmap Anchorstone(int seed)
    {
        Bitmap b = Fill(0x24222B, 0.35, seed);
        for (int i = 0; i < 6; i++) b.SetPixel((int)(H(i, 1, seed) * 16), (int)(H(i, 2, seed) * 16), C(0x5E4F78));
        return b;
    }
    public static Bitmap Sand(int baseRgb, int seed)
    {
        Bitmap b = Fill(baseRgb, 0.07, seed);
        for (int i = 0; i < 10; i++) b.SetPixel((int)(H(i, 1, seed) * 16), (int)(H(i, 2, seed) * 16), Mul(C(baseRgb), H(i, 3, seed) < 0.5 ? 0.88 : 1.08));
        return b;
    }
    public static Bitmap Shingle(int seed)
    {
        Bitmap b = New(16, 16);
        for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
            double d1, d2; int id;
            Cells(x, y, 18, seed, out d1, out d2, out id);
            Color pebble = Mix(C(0x8C8379), C(0x6F737B), H(id, 4, seed));
            pebble = Mul(pebble, 0.85 + H(id, 6, seed) * 0.3 + (1.8 - d1) * 0.05);
            b.SetPixel(x, y, d2 - d1 < 0.7 ? C(0x4E4A46) : pebble);
        }
        return b;
    }
    public static Bitmap Sandrock(bool top, int seed)
    {
        Bitmap b = New(16, 16);
        for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
            double band = top ? 0 : Math.Sin((y + N(x, y, seed) * 2.5) * Math.PI / 2.7) * 0.06;
            Color c = Mul(C(0xCDB57E), 1 + band + (N(x, y, seed) - 0.5) * 0.1);
            if (!top && (y == 5 || y == 11)) c = Mul(c, 0.86);
            b.SetPixel(x, y, c);
        }
        return b;
    }
    public static Bitmap Clay(int seed)
    {
        Bitmap b = New(16, 16);
        for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++)
            b.SetPixel(x, y, Mul(C(0x9AA1B0), 1 + (N(x, y, seed) - 0.5) * 0.08 + Math.Sin(y * 0.9 + N(x, y, seed) * 3) * 0.025));
        return b;
    }
    public static Bitmap Ore(int stoneRgb, int oreRgb, int hiRgb, int clusters, int seed, bool crystal)
    {
        Bitmap b = Stone(stoneRgb, 11);
        for (int k = 0; k < clusters; k++) {
            int cx = 2 + (int)(H(k, 1, seed) * 12), cy = 2 + (int)(H(k, 2, seed) * 12);
            int n = crystal ? 3 : 4 + (int)(H(k, 3, seed) * 3);
            for (int i = 0; i < n; i++) {
                int x = cx + (int)(H(k, 10 + i, seed) * 3) - 1, y = cy + (int)(H(k, 20 + i, seed) * 3) - 1;
                if (crystal) { x = cx + (i == 1 ? 1 : 0); y = cy - i; }
                b.SetPixel(Mod(x, 16), Mod(y, 16), i == 0 ? C(hiRgb) : C(oreRgb));
            }
            b.SetPixel(Mod(cx + 1, 16), Mod(cy + 1, 16), Mul(C(oreRgb), 0.6));
        }
        return b;
    }

    // ---- turf and snow ---------------------------------------------------------------------------------
    public static Bitmap TurfTop(int baseRgb, int seed)
    {
        Bitmap b = New(16, 16);
        Color c = C(baseRgb);
        for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
            double blades = H(x, y / 2, seed) < 0.18 ? 0.12 : 0;   // short upright light strokes
            b.SetPixel(x, y, Mul(c, 1 + (N(x, y, seed) - 0.5) * 0.3 + blades));
        }
        return b;
    }
    public static Bitmap FringeSide(int topRgb, int seed, bool snow)
    {
        // Soil with the top's colour hanging over its upper edge in soft drips.
        Bitmap b = Soil(seed + 1);
        Color top = C(topRgb);
        for (int x = 0; x < 16; x++) {
            int depth = 3 + (int)(H(x / 2, 0, seed) * 2.2) + (H(x, 1, seed) < 0.25 ? 1 : 0);
            for (int y = 0; y < depth; y++) {
                Color c = Mul(top, 1 + (N(x, y, seed + 5) - 0.5) * 0.25);
                if (y == depth - 1) c = Mul(c, snow ? 0.9 : 0.8);
                b.SetPixel(x, y, c);
            }
        }
        return b;
    }
    public static Bitmap SnowTop(int seed)
    {
        Bitmap b = Fill(0xEEF3FA, 0.05, seed);
        for (int i = 0; i < 4; i++) b.SetPixel((int)(H(i, 1, seed) * 16), (int)(H(i, 2, seed) * 16), C(0xFFFFFF));
        for (int i = 0; i < 4; i++) b.SetPixel((int)(H(i, 3, seed) * 16), (int)(H(i, 4, seed) * 16), C(0xC9D6EA));
        return b;
    }
    public static Bitmap Ice(int seed)
    {
        Bitmap b = New(16, 16);
        for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++)
            b.SetPixel(x, y, Alpha(Mul(C(0xA8D4F0), 1 + (N(x, y, seed) - 0.5) * 0.12), 200));
        int px = 3, py = 2;
        for (int i = 0; i < 9; i++) { b.SetPixel(Mod(px, 16), Mod(py, 16), Alpha(C(0xF2FAFF), 230)); px += H(i, 1, seed) < 0.5 ? 1 : 2; py += 1; }
        return b;
    }

    // ---- wood --------------------------------------------------------------------------------------------
    public static Bitmap Bark(int baseRgb, int darkRgb, int seed, bool pale)
    {
        Bitmap b = New(16, 16);
        for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
            double ridge = Math.Sin((x + N(x / 2 * 2, y, seed) * 3) * Math.PI / 2.0);
            Color c = Mul(C(baseRgb), 1 + ridge * 0.1 + (N(x, y, seed) - 0.5) * 0.15);
            if (ridge < -0.75) c = C(darkRgb);
            b.SetPixel(x, y, c);
        }
        if (pale) for (int i = 0; i < 3; i++) {   // ashwood: short dark marks across
            int x = (int)(H(i, 1, seed) * 13), y = (int)(H(i, 2, seed) * 16);
            for (int k = 0; k < 3; k++) b.SetPixel(x + k, y, C(darkRgb));
        }
        return b;
    }
    public static Bitmap LogTop(int barkRgb, int woodRgb, int seed)
    {
        Bitmap b = New(16, 16);
        for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
            double dx = x - 7.5, dy = y - 7.5, r = Math.Sqrt(dx * dx + dy * dy);
            Color c;
            if (r > 6.8) c = Mul(C(barkRgb), 0.95 + H(x, y, seed) * 0.1);
            else { double ring = Math.Sin(r * 2.2 + N(x, y, seed) * 1.5); c = Mul(C(woodRgb), 1 + ring * 0.07); }
            b.SetPixel(x, y, c);
        }
        return b;
    }
    public static Bitmap Planks(int seed)
    {
        // Three upright boards of different widths, each with its own tint, grain and a peg.
        Bitmap b = New(16, 16);
        int[] edges = { 0, 5, 11, 16 };
        for (int k = 0; k < 3; k++) {
            double tint = 0.92 + H(k, 1, seed) * 0.16;
            int seam = (int)(H(k, 2, seed) * 16);
            for (int x = edges[k]; x < edges[k + 1]; x++) for (int y = 0; y < 16; y++) {
                double grain = Math.Sin((x * 1.7 + N(x, y, seed) * 4) * 1.3) * 0.05;
                Color c = Mul(C(0xB38A57), tint + grain);
                if (x == edges[k + 1] - 1) c = Mul(C(0xB38A57), 0.62);
                if (y == seam && x != edges[k + 1] - 1) c = Mul(C(0xB38A57), 0.7);
                b.SetPixel(x, y, c);
            }
            b.SetPixel(edges[k] + 1, Mod(seam + 2, 16), C(0x6E5032));
        }
        return b;
    }
    public static Bitmap Leaves(int baseRgb, int hiRgb, int seed, double holes)
    {
        // Clumps of leaves with see-through gaps.
        Bitmap b = New(16, 16);
        for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
            double d1, d2; int id;
            Cells(x, y, 12, seed, out d1, out d2, out id);
            if (d1 > 2.6 && H(x, y, seed + 9) < holes) continue;
            Color c = Mul(C(baseRgb), 0.8 + H(id, 3, seed) * 0.3 + (2.0 - d1) * 0.06);
            if (d1 < 0.9 && H(id, 4, seed) < 0.5) c = C(hiRgb);
            if (d2 - d1 < 0.6) c = Mul(C(baseRgb), 0.62);
            b.SetPixel(x, y, c);
        }
        return b;
    }
    public static Bitmap Needles(int seed)
    {
        Bitmap b = New(16, 16);
        for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
            double v = H(x + y, y, seed);
            bool needle = ((x + y) % 3 == 0) || ((x - y + 32) % 4 == 0);
            if (!needle && v < 0.55) continue;
            b.SetPixel(x, y, Mul(C(0x3E6B57), 0.8 + v * 0.4));
        }
        return b;
    }

    // ---- liquids, glass ----------------------------------------------------------------------------------
    public static Bitmap Water(int seed)
    {
        Bitmap b = New(16, 16);
        for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
            double wave = Math.Sin((x + Math.Sin(y * 0.8) * 2) * Math.PI / 4 + y * 0.4);
            Color c = Mul(C(0x2F6FB8), 1 + (N(x, y, seed) - 0.5) * 0.18 + (wave > 0.85 ? 0.25 : 0));
            b.SetPixel(x, y, Alpha(c, 175));
        }
        return b;
    }
    public static Bitmap Lava(int seed)
    {
        Bitmap b = New(16, 16);
        for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
            double d1, d2; int id;
            Cells(x, y, 7, seed, out d1, out d2, out id);
            double vein = Math.Max(0, 1 - (d2 - d1) / 1.6);
            b.SetPixel(x, y, Mix(Mul(C(0xC4400F), 0.9 + N(x, y, seed) * 0.2), C(0xFFD24A), vein));
        }
        return b;
    }
    public static Bitmap Glass()
    {
        Bitmap b = New(16, 16);
        Color frame = C(0xDDEBF2), glint = Alpha(C(0xFFFFFF), 160);
        for (int i = 0; i < 16; i++) { b.SetPixel(i, 0, frame); b.SetPixel(i, 15, frame); b.SetPixel(0, i, frame); b.SetPixel(15, i, frame); }
        for (int i = 3; i < 8; i++) b.SetPixel(i, 11 - i, glint);
        for (int i = 9; i < 12; i++) b.SetPixel(i, 16 - i, glint);
        return b;
    }

    // ---- plants (cross-shaped, on transparency) ------------------------------------------------------------
    static void Line(Bitmap b, int x0, int y0, int x1, int y1, Color c)
    {
        int n = Math.Max(Math.Abs(x1 - x0), Math.Abs(y1 - y0));
        for (int i = 0; i <= n; i++) {
            int x = x0 + (n == 0 ? 0 : (x1 - x0) * i / n), y = y0 + (n == 0 ? 0 : (y1 - y0) * i / n);
            if (x >= 0 && x < 16 && y >= 0 && y < 16) b.SetPixel(x, y, c);
        }
    }
    public static Bitmap TallGrass(int seed)
    {
        Bitmap b = New(16, 16);
        for (int k = 0; k < 7; k++) {
            int x = 1 + (int)(H(k, 1, seed) * 14), top = 3 + (int)(H(k, 2, seed) * 7), lean = (int)(H(k, 3, seed) * 5) - 2;
            Color c = Mul(C(0x5E9A3F), 0.8 + H(k, 4, seed) * 0.35);
            Line(b, x, 15, x + lean, top, c);
        }
        return b;
    }
    public static Bitmap Flower(int petalRgb, int centreRgb, bool cup, int seed)
    {
        Bitmap b = New(16, 16);
        Color stem = C(0x4C7F35);
        Line(b, 8, 15, 8, 7, stem);
        Line(b, 8, 12, 10, 10, stem); b.SetPixel(11, 10, stem);
        if (cup) {   // a blue cup opening upward
            Color p = C(petalRgb), dark = Mul(C(petalRgb), 0.7);
            for (int x = 5; x <= 11; x++) b.SetPixel(x, 4, p);
            for (int x = 6; x <= 10; x++) { b.SetPixel(x, 5, p); b.SetPixel(x, 6, dark); }
            b.SetPixel(5, 3, p); b.SetPixel(11, 3, p); b.SetPixel(8, 4, C(centreRgb));
        } else {     // five petals round a centre
            Color p = C(petalRgb);
            int[,] pts = { { 8, 3 }, { 6, 4 }, { 10, 4 }, { 7, 6 }, { 9, 6 }, { 8, 2 }, { 5, 5 }, { 11, 5 } };
            for (int i = 0; i < 8; i++) b.SetPixel(pts[i, 0], pts[i, 1], i < 5 ? p : Mul(p, 0.8));
            b.SetPixel(8, 4, C(centreRgb)); b.SetPixel(8, 5, Mul(C(centreRgb), 0.8));
        }
        return b;
    }
    public static Bitmap Thornstalk(int seed)
    {
        Bitmap b = New(16, 16);
        Color g = C(0x5C8A3A), d = C(0x3F6528), spike = C(0xE7DDB0);
        for (int y = 2; y < 16; y++) { b.SetPixel(7, y, g); b.SetPixel(8, y, d); }
        for (int y = 4; y < 15; y += 3) { b.SetPixel(6, y, spike); b.SetPixel(9, y + 1, spike); }
        Line(b, 8, 9, 11, 6, g); b.SetPixel(11, 5, g); b.SetPixel(12, 6, spike);
        b.SetPixel(7, 1, C(0xE36A8A));
        return b;
    }
    public static Bitmap DryShrub(int seed)
    {
        Bitmap b = New(16, 16);
        Color c = C(0x8A6A43);
        Line(b, 8, 15, 8, 9, c); Line(b, 8, 11, 4, 6, c); Line(b, 8, 10, 12, 5, c); Line(b, 8, 9, 7, 4, c);
        Line(b, 5, 7, 3, 7, c); Line(b, 11, 6, 13, 7, c);
        return b;
    }
    public static Bitmap Capmushroom(int seed)
    {
        Bitmap b = New(16, 16);
        Color stem = C(0xE8E0CC), cap = C(0xA9785B), spot = C(0xF6E9A8);
        for (int y = 9; y < 16; y++) { b.SetPixel(7, y, stem); b.SetPixel(8, y, Mul(stem, 0.85)); }
        for (int x = 4; x <= 11; x++) { b.SetPixel(x, 8, cap); b.SetPixel(x, 7, cap); }
        for (int x = 5; x <= 10; x++) b.SetPixel(x, 6, cap);
        for (int x = 4; x <= 11; x++) b.SetPixel(x, 9, Mul(cap, 0.65));
        b.SetPixel(6, 7, spot); b.SetPixel(9, 6, spot); b.SetPixel(10, 8, spot);
        return b;
    }
    public static Bitmap Torch()
    {
        Bitmap b = New(16, 16);
        Color wood = C(0x7A5A36), dark = C(0x5A3F24);
        for (int y = 7; y < 16; y++) { b.SetPixel(7, y, wood); b.SetPixel(8, y, dark); }
        b.SetPixel(7, 6, C(0x3A2A1A)); b.SetPixel(8, 6, C(0x3A2A1A));
        b.SetPixel(7, 5, C(0xFF9C2E)); b.SetPixel(8, 5, C(0xFFB347));
        b.SetPixel(7, 4, C(0xFFD970)); b.SetPixel(8, 4, C(0xFFE9A0));
        b.SetPixel(7, 3, C(0xFFF4C8)); b.SetPixel(8, 3, Alpha(C(0xFFF4C8), 200));
        b.SetPixel(6, 4, Alpha(C(0xFF9C2E), 200)); b.SetPixel(9, 5, Alpha(C(0xFF9C2E), 200));
        return b;
    }
    public static Bitmap Sun()
    {
        Bitmap b = New(16, 16);
        for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
            double dx = x - 7.5, dy = y - 7.5, r = Math.Sqrt(dx * dx + dy * dy);
            if (r < 4.5) b.SetPixel(x, y, C(0xFFF1BE));
            else if (r < 6.5) b.SetPixel(x, y, Alpha(C(0xFFD98A), (int)(200 * (6.5 - r) / 2)));
        }
        return b;
    }
    public static Bitmap Moon()
    {
        Bitmap b = New(16, 16);
        for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
            double dx = x - 7.5, dy = y - 7.5, r = Math.Sqrt(dx * dx + dy * dy);
            double ex = x - 10, ey = y - 6.5, r2 = Math.Sqrt(ex * ex + ey * ey);
            if (r < 5 && r2 > 4.2) b.SetPixel(x, y, Mul(C(0xE4E8F4), 0.92 + H(x, y, 3) * 0.12));
        }
        return b;
    }

    // ---- HUD and HOME Menu ----------------------------------------------------------------------------------
    // ---- workbench, kiln, crate --------------------------------------------------------------------------
    static void Rect(Bitmap b, int x0, int y0, int x1, int y1, Color c)
    {
        for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) if (x >= 0 && x < 16 && y >= 0 && y < 16) b.SetPixel(x, y, c);
    }
    public static Bitmap WorkbenchTop()
    {
        Bitmap b = Planks(40);
        Color frame = C(0x5E4128), inner = C(0x8C6A44);
        for (int i = 0; i < 16; i++) { b.SetPixel(i, 0, frame); b.SetPixel(i, 15, frame); b.SetPixel(0, i, frame); b.SetPixel(15, i, frame); }
        for (int i = 3; i <= 12; i++) { b.SetPixel(i, 3, inner); b.SetPixel(i, 12, inner); b.SetPixel(3, i, inner); b.SetPixel(12, i, inner); }
        // A little square and a mallet scratched into the surface.
        Rect(b, 5, 5, 7, 6, C(0x6E5032)); Rect(b, 6, 7, 6, 10, C(0x6E5032));
        Line(b, 9, 10, 11, 6, C(0x6E5032));
        return b;
    }
    public static Bitmap WorkbenchSide()
    {
        Bitmap b = Planks(41);
        Color dark = C(0x4A3320), mid = C(0x6E5032);
        Rect(b, 0, 0, 15, 3, mid);                                  // the thick top board
        for (int x = 0; x < 16; x++) b.SetPixel(x, 3, dark);
        Rect(b, 3, 7, 12, 15, C(0x3A281A));                         // the open space between the legs
        Rect(b, 3, 7, 12, 7, dark);
        Line(b, 4, 9, 7, 9, C(0x8C6A44)); Line(b, 8, 11, 11, 11, C(0x8C6A44));   // a shelf of tools
        return b;
    }
    static Bitmap Masonry(int seed)
    {
        // Rough stone blocks laid in courses, light mortar.
        Bitmap b = New(16, 16);
        for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
            int row = y / 5, off = (row & 1) * 4;
            bool mortar = (y % 5 == 4) || ((x + off) % 8 == 7);
            Color c = mortar ? C(0x5A5650) : Mul(C(0x8D8A84), 0.88 + H((x + off) / 8, row, seed) * 0.2 + (N(x, y, seed) - 0.5) * 0.12);
            b.SetPixel(x, y, c);
        }
        return b;
    }
    public static Bitmap KilnTop()
    {
        Bitmap b = Masonry(42);
        Rect(b, 5, 5, 10, 10, C(0x2A2624)); Rect(b, 6, 6, 9, 9, C(0x161413));
        return b;
    }
    public static Bitmap KilnSide() { return Masonry(43); }
    public static Bitmap KilnFront(bool lit)
    {
        Bitmap b = Masonry(44);
        // An arched mouth.
        for (int y = 6; y <= 13; y++) for (int x = 4; x <= 11; x++) {
            double dx = x - 7.5, dy = y - 8.5;
            if (y < 9 && dx * dx + dy * dy * 1.6 > 16) continue;
            Color c = C(0x141212);
            if (lit) c = Mix(C(0xFF6A1E), C(0xFFE08A), (y - 6) / 9.0 * (0.6 + H(x, y, 45) * 0.4));
            b.SetPixel(x, y, c);
        }
        Rect(b, 3, 14, 12, 14, C(0x5A5650));
        if (lit) { b.SetPixel(6, 13, C(0xFFF4C8)); b.SetPixel(9, 12, C(0xFFF4C8)); }
        return b;
    }
    static Bitmap Boards(int seed)
    {
        // Horizontal boards (a crate is nailed, not jointed like planks).
        Bitmap b = New(16, 16);
        for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
            int board = y / 4;
            Color c = Mul(C(0xA77F4E), 0.9 + H(board, 1, seed) * 0.15 + Math.Sin((y * 2.1 + N(x, y, seed) * 3)) * 0.04);
            if (y % 4 == 3) c = Mul(C(0xA77F4E), 0.62);
            b.SetPixel(x, y, c);
        }
        return b;
    }
    public static Bitmap CrateSide(bool front)
    {
        Bitmap b = Boards(46);
        Color frame = C(0x5C3F24), nail = C(0xC8C4BC);
        for (int i = 0; i < 16; i++) { b.SetPixel(i, 0, frame); b.SetPixel(i, 15, frame); b.SetPixel(0, i, frame); b.SetPixel(15, i, frame);
                                       b.SetPixel(i, 1, frame); b.SetPixel(1, i, frame); b.SetPixel(14, i, frame); b.SetPixel(i, 14, frame); }
        Line(b, 2, 13, 13, 2, frame); Line(b, 3, 13, 13, 3, frame);  // a brace corner to corner
        b.SetPixel(2, 2, nail); b.SetPixel(13, 2, nail); b.SetPixel(2, 13, nail); b.SetPixel(13, 13, nail);
        if (front) { Rect(b, 6, 6, 9, 9, C(0x3A281A)); Rect(b, 7, 7, 8, 8, C(0xB8A070)); }   // a latch
        return b;
    }
    public static Bitmap CrateTop()
    {
        Bitmap b = Boards(47);
        Color frame = C(0x5C3F24);
        for (int i = 0; i < 16; i++) { b.SetPixel(i, 0, frame); b.SetPixel(i, 15, frame); b.SetPixel(0, i, frame); b.SetPixel(15, i, frame); }
        return b;
    }

    // ---- items -------------------------------------------------------------------------------------------
    static void Thick(Bitmap b, int x0, int y0, int x1, int y1, Color c, Color edge)
    {
        Line(b, x0 + 1, y0, x1 + 1, y1, edge);
        Line(b, x0, y0, x1, y1, c);
    }
    public static Bitmap Stick()
    {
        Bitmap b = New(16, 16);
        Thick(b, 3, 13, 12, 4, C(0x9A7548), C(0x5E4128));
        b.SetPixel(12, 3, C(0xB8935F));
        return b;
    }
    static Bitmap Lump(int baseRgb, int hiRgb, int seed)
    {
        Bitmap b = New(16, 16);
        for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
            double dx = (x - 7.5) / 5.5, dy = (y - 8.0) / 4.8;
            double r = dx * dx + dy * dy + (H(x / 2, y / 2, seed) - 0.5) * 0.35;
            if (r > 1) continue;
            Color c = Mul(C(baseRgb), 0.8 + H(x, y, seed + 1) * 0.35);
            if (dx + dy < -0.6 && H(x, y, seed + 2) < 0.5) c = C(hiRgb);
            b.SetPixel(x, y, c);
        }
        return b;
    }
    public static Bitmap Coal() { return Lump(0x26252A, 0x6A6874, 50); }
    public static Bitmap Charcoal()
    {
        Bitmap b = Lump(0x3E2E25, 0x8A6A52, 51);
        b.SetPixel(6, 9, C(0xC86A2A)); b.SetPixel(10, 7, C(0xC86A2A));   // embers still in it
        return b;
    }
    public static Bitmap Bar(int baseRgb, int hiRgb, int darkRgb)
    {
        // A stubby bar seen from above-front: a light top, a darker front.
        Bitmap b = New(16, 16);
        for (int x = 3; x <= 12; x++) { b.SetPixel(x, 6, C(hiRgb)); b.SetPixel(x, 7, C(hiRgb)); }
        for (int x = 2; x <= 13; x++) for (int y = 8; y <= 10; y++) b.SetPixel(x, y, C(baseRgb));
        for (int x = 2; x <= 13; x++) b.SetPixel(x, 11, C(darkRgb));
        b.SetPixel(2, 7, C(darkRgb)); b.SetPixel(13, 7, C(darkRgb));
        b.SetPixel(4, 9, C(hiRgb)); b.SetPixel(5, 9, C(hiRgb));
        return b;
    }
    public static Bitmap Shard()
    {
        Bitmap b = New(16, 16);
        Color mid = C(0x4FA8F0), hi = C(0xBFE6FF), dark = C(0x2E6FB8);
        int[] half = { 0, 1, 1, 2, 2, 3, 3, 3, 3, 2, 2, 1, 1, 0 };
        for (int i = 0; i < half.Length; i++) {
            int y = 1 + i;
            for (int x = 8 - half[i]; x <= 7 + half[i]; x++) b.SetPixel(x, y, x < 8 ? mid : dark);
        }
        Line(b, 7, 3, 6, 8, hi); b.SetPixel(8, 2, hi);
        return b;
    }
    public static Bitmap Bowl(bool full)
    {
        Bitmap b = New(16, 16);
        Color wood = C(0x8C6A44), dark = C(0x5E4128), rim = C(0xB08A5A);
        for (int y = 8; y <= 13; y++) {
            int w = y < 11 ? 7 : 7 - (y - 10) * 2;
            for (int x = 8 - w; x <= 7 + w; x++) b.SetPixel(x, y, y == 13 || x == 8 - w || x == 7 + w ? dark : wood);
        }
        for (int x = 1; x <= 14; x++) b.SetPixel(x, 7, rim);
        if (full) {
            for (int x = 2; x <= 13; x++) b.SetPixel(x, 7, C(0xB07A4A));
            for (int x = 3; x <= 12; x++) b.SetPixel(x, 6, C(0x9A6238));
            b.SetPixel(5, 6, C(0xE8E0CC)); b.SetPixel(9, 6, C(0xA9785B)); b.SetPixel(11, 6, C(0xE8E0CC));
        }
        return b;
    }
    // Tilled soil: furrows across the top (darker and glossier when watered).
    public static Bitmap Tilled(bool wet, int seed)
    {
        Bitmap b = Fill(wet ? 0x4E3424 : 0x7A5436, 0.14, seed);
        for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
            int r = y % 4;
            Color c = b.GetPixel(x, y);
            if (r == 3) c = Mul(c, 0.68);                     // the furrow's floor
            else if (r == 0) c = Mul(c, 1.14);                // the ridge catching the light
            if (wet && r == 3 && H(x, y, seed) < 0.3) c = C(0x3E5A6E);
            b.SetPixel(x, y, c);
        }
        return b;
    }
    // Grain at four stages: green shoots, taller stalks, heads forming, ripe gold with drooping heads.
    public static Bitmap Grain(int stage, int seed)
    {
        Bitmap b = New(16, 16);
        int top = new int[] { 11, 7, 4, 2 }[stage];
        for (int k = 0; k < 6; k++) {
            int x = 1 + k * 3 - (k > 2 ? 1 : 0) + (int)(H(k, 1, seed) * 2);
            int t = top + (int)(H(k, 2, seed) * 3);
            int lean = (int)(H(k, 3, seed) * 3) - 1;
            Color stalk = stage == 3 ? Mix(C(0xC9A646), C(0xA88A34), H(k, 4, seed)) : stage == 2 ? Mix(C(0x7FA23A), C(0xB4B050), H(k, 4, seed)) : Mul(C(0x5E9A3F), 0.85 + H(k, 4, seed) * 0.3);
            Line(b, x, 15, x + lean, t, stalk);
            if (stage >= 2) {                                    // the head: a little column of kernels
                Color head = stage == 3 ? C(0xE8C860) : C(0xA7B85A), dark = stage == 3 ? C(0xB08A2C) : C(0x76923A);
                int hx = x + lean + (stage == 3 ? 1 : 0);
                for (int i = 0; i < 4; i++) { int y = t + i - (stage == 3 ? 0 : 1); if (y >= 0 && y < 16 && hx >= 0 && hx < 16) b.SetPixel(hx, y, i % 2 == 0 ? head : dark); }
                if (hx + 1 < 16 && t + 1 >= 0) b.SetPixel(hx + 1, Math.Max(0, t + 1), head);
            }
        }
        return b;
    }
    public static Bitmap Seeds()
    {
        Bitmap b = New(16, 16);
        int[,] p = { {4,9}, {7,7}, {10,10}, {6,12}, {11,6}, {8,11}, {12,12}, {5,6} };
        for (int i = 0; i < p.GetLength(0); i++) {
            b.SetPixel(p[i, 0], p[i, 1], C(0xC8B070)); b.SetPixel(p[i, 0] + 1, p[i, 1], C(0x8A7440));
            b.SetPixel(p[i, 0], p[i, 1] + 1, C(0x6E5A30));
        }
        return b;
    }
    public static Bitmap GrainBundle()
    {
        Bitmap b = New(16, 16);
        for (int k = 0; k < 5; k++) {
            int x = 4 + k * 2;
            Line(b, 8, 15, x, 4, C(0xC9A646));
            for (int i = 0; i < 4; i++) b.SetPixel(x + (k < 2 ? -1 : k > 2 ? 1 : 0), 1 + i, i % 2 == 0 ? C(0xE8C860) : C(0xB08A2C));
        }
        for (int x = 6; x <= 10; x++) b.SetPixel(x, 10, C(0x7A5A36));   // the tie
        return b;
    }
    public static Bitmap Loaf(bool baked)
    {
        Bitmap b = New(16, 16);
        for (int y = 4; y < 14; y++) for (int x = 1; x < 15; x++) {
            double dx = (x - 7.5) / 6.8, dy = (y - 9.5) / 4.6;
            if (dx * dx + dy * dy > 1 || (y > 12 && Math.Abs(dx) > 0.8)) continue;
            Color c = baked ? Mix(C(0xD9A35A), C(0x8C5A2A), (y - 4) / 10.0 + dx * 0.15) : Mix(C(0xF0E2C0), C(0xC8B48C), (y - 4) / 10.0);
            b.SetPixel(x, y, c);
        }
        if (baked) for (int i = 0; i < 3; i++) Line(b, 4 + i * 3, 6, 6 + i * 3, 8, C(0xF2D08A));   // the slashes on top
        return b;
    }
    // The straw bed: a straw mattress in a plank frame, a rough grey-green blanket over the lower part. Its side
    // face shows only the picture's bottom 5 rows (the block is 5/16 high): blanket over a frame board.
    public static Bitmap StrawBed(bool top, int seed)
    {
        Bitmap b = New(16, 16);
        for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
            Color c;
            if (top) {
                bool frame = x == 0 || x == 15 || y == 0 || y == 15;
                bool blanket = y >= 6 && !frame;
                if (frame) c = Mul(C(0x8C6A44), 0.9 + H(x, y, seed) * 0.2);
                else if (blanket) {
                    c = Mul(C(0x6E7A64), 0.9 + N(x, y, seed) * 0.25);
                    if (y == 6) c = Mul(c, 1.2);                                // the folded edge
                    if ((x + y * 3) % 7 == 0) c = Mul(c, 0.88);                  // a coarse weave
                } else {
                    c = Mix(C(0xD8BC6A), C(0xB0903C), H(x / 2, y, seed));         // straw, in short strands
                    if (H(x, y, seed + 5) < 0.12) c = C(0xF0DA8A);
                }
            } else {
                if (y >= 13) c = Mul(C(0x7A5A36), y == 13 ? 1.1 : 0.9);           // the frame board
                else if (y >= 11) c = Mul(C(0x6E7A64), 0.95 + H(x, y, seed) * 0.15);   // blanket hanging over
                else c = Mix(C(0xD8BC6A), C(0xB0903C), H(x / 2, y, seed));
            }
            b.SetPixel(x, y, c);
        }
        return b;
    }
    public static Bitmap Wildpear()
    {
        Bitmap b = New(16, 16);
        for (int y = 3; y < 15; y++) for (int x = 2; x < 14; x++) {
            double dx = x - 7.5, dyLow = (y - 10.5) / 4.0, dyTop = (y - 6.0) / 3.0;
            bool body = dx * dx / 16.0 + dyLow * dyLow <= 1 || (y < 9 && dx * dx / 5.0 + dyTop * dyTop <= 1);
            if (!body) continue;
            Color c = Mix(C(0xB9C24A), C(0x7FA23A), (x - 2) / 12.0);
            if (x < 6 && y > 6 && y < 11) c = C(0xE2E58A);
            b.SetPixel(x, y, c);
        }
        b.SetPixel(8, 2, C(0x5E4128)); b.SetPixel(8, 1, C(0x5E4128));
        b.SetPixel(9, 1, C(0x5C8A3A)); b.SetPixel(10, 1, C(0x5C8A3A)); b.SetPixel(10, 2, C(0x4C7A2A));
        return b;
    }

    // Tools: a handle from the lower left to the upper right, and a head in the material's colours.
    public static Bitmap Tool(string kind, int baseRgb, int hiRgb, int darkRgb)
    {
        Bitmap b = New(16, 16);
        Color m = C(baseRgb), hi = C(hiRgb), dk = C(darkRgb);
        if (kind == "sword") {
            Thick(b, 2, 13, 4, 11, C(0x7A5A36), C(0x4A3320));             // grip
            Line(b, 2, 10, 6, 14, dk); Line(b, 3, 10, 6, 13, m);           // guard
            for (int i = 0; i < 9; i++) { b.SetPixel(5 + i, 10 - i, m); b.SetPixel(6 + i, 10 - i, dk); b.SetPixel(5 + i, 9 - i, hi); }
            b.SetPixel(14, 1, hi);
            return b;
        }
        Thick(b, 2, 13, 11, 4, C(0x9A7548), C(0x5E4128));                  // the handle
        if (kind == "pick") {
            // A curved head across the top end.
            int[,] arc = { {5,2}, {6,2}, {7,2}, {8,2}, {9,3}, {10,3}, {11,4}, {12,5}, {12,6}, {13,7}, {13,8}, {13,9}, {13,10} };
            for (int i = 0; i < arc.GetLength(0); i++) {
                b.SetPixel(arc[i, 0], arc[i, 1], m);
                b.SetPixel(arc[i, 0] - 1, arc[i, 1] + 1, i < 4 || i > 9 ? dk : m);
            }
            b.SetPixel(5, 2, hi); b.SetPixel(6, 2, hi); b.SetPixel(13, 9, dk); b.SetPixel(13, 10, dk); b.SetPixel(4, 3, dk);
        } else if (kind == "axe") {
            // A blade swept back from the top of the handle, its cutting edge (light) on the left.
            int[,] rows = { {1, 8, 11}, {2, 6, 11}, {3, 5, 10}, {4, 5, 9}, {5, 6, 8}, {6, 7, 7} };
            for (int i = 0; i < rows.GetLength(0); i++)
                for (int x = rows[i, 1]; x <= rows[i, 2]; x++) b.SetPixel(x, rows[i, 0], x == rows[i, 1] ? hi : x == rows[i, 2] ? dk : m);
            b.SetPixel(12, 2, dk); b.SetPixel(12, 3, C(0x5E4128));
        } else if (kind == "hoe") {
            // A narrow flat blade hooked forward off the top of the handle.
            for (int x = 8; x <= 13; x++) { b.SetPixel(x, 2, x == 8 ? hi : m); b.SetPixel(x, 3, x >= 12 ? dk : m); }
            b.SetPixel(7, 3, hi); b.SetPixel(7, 4, m); b.SetPixel(6, 4, hi); b.SetPixel(6, 5, dk);
            b.SetPixel(12, 4, C(0x5E4128));
        } else if (kind == "shovel") {
            for (int y = 1; y <= 6; y++) for (int x = 10; x <= 14; x++) {
                double dx = x - 12, dy = y - 3.5;
                if (dx * dx / 6.0 + dy * dy / 9.0 <= 1) b.SetPixel(x, y, m);
            }
            Line(b, 11, 1, 10, 4, hi); Line(b, 14, 3, 13, 6, dk);
        }
        return b;
    }
    public static Bitmap Bubble()
    {
        Bitmap b = New(8, 8);
        for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) {
            double dx = x - 3.5, dy = y - 3.5, r = Math.Sqrt(dx * dx + dy * dy);
            if (r > 3.6) continue;
            b.SetPixel(x, y, r > 2.6 ? C(0x2E6FB8) : Alpha(C(0x9FD4FF), 170));
        }
        b.SetPixel(2, 2, C(0xFFFFFF)); b.SetPixel(3, 2, C(0xE8F6FF));
        return b;
    }

    public static Bitmap Heart(int fill)   // fill: 0 empty, 1 half, 2 full
    {
        string[] shape = {
            "..XX.XX..",
            ".XRRXRRX.",
            "XRRRRRRRX",
            "XRRRRRRRX",
            ".XRRRRRX.",
            "..XRRRX..",
            "...XRX...",
            "....X....",
        };
        Bitmap b = New(9, 8);
        for (int y = 0; y < 8; y++) for (int x = 0; x < 9; x++) {
            char ch = shape[y][x];
            if (ch == 'X') b.SetPixel(x, y, C(0x2A1418));
            else if (ch == 'R') {
                bool on = fill == 2 || (fill == 1 && x < 5);
                Color c = on ? (y < 3 && x < 4 ? C(0xFF8A8A) : C(0xD8364A)) : C(0x4A2E34);
                b.SetPixel(x, y, c);
            }
        }
        return b;
    }
}
'@

Add-Type -TypeDefinition $code -ReferencedAssemblies System.Drawing
[Tex]::Root = $root

$pics = [ordered]@{
    "gfx/blocks/stone.png"          = { [Tex]::Stone(0x7C8089, 1) }
    "gfx/blocks/soil.png"           = { [Tex]::Soil(2) }
    "gfx/blocks/turf_top.png"       = { [Tex]::TurfTop(0x5E9A3F, 3) }
    "gfx/blocks/turf_side.png"      = { [Tex]::FringeSide(0x5E9A3F, 4, $false) }
    "gfx/blocks/rubble.png"         = { [Tex]::Rubble(5) }
    "gfx/blocks/planks.png"         = { [Tex]::Planks(6) }
    "gfx/blocks/anchorstone.png"    = { [Tex]::Anchorstone(7) }
    "gfx/blocks/water.png"          = { [Tex]::Water(8) }
    "gfx/blocks/lava.png"           = { [Tex]::Lava(9) }
    "gfx/blocks/sand.png"           = { [Tex]::Sand(0xDCCA95, 10) }
    "gfx/blocks/shingle.png"        = { [Tex]::Shingle(11) }
    "gfx/blocks/sandrock_top.png"   = { [Tex]::Sandrock($true, 12) }
    "gfx/blocks/sandrock_side.png"  = { [Tex]::Sandrock($false, 13) }
    "gfx/blocks/log_side.png"       = { [Tex]::Bark(0x6B4A2E, 0x452E1B, 14, $false) }
    "gfx/blocks/log_top.png"        = { [Tex]::LogTop(0x6B4A2E, 0xB89060, 15) }
    "gfx/blocks/leaves.png"         = { [Tex]::Leaves(0x467E32, 0x6FA64A, 16, 0.55) }
    "gfx/blocks/pine_log_side.png"  = { [Tex]::Bark(0x4E3826, 0x30211A, 17, $false) }
    "gfx/blocks/pine_log_top.png"   = { [Tex]::LogTop(0x4E3826, 0xA9875E, 18) }
    "gfx/blocks/pine_needles.png"   = { [Tex]::Needles(19) }
    "gfx/blocks/ash_log_side.png"   = { [Tex]::Bark(0xB4AABF, 0x6E6479, 20, $false) }
    "gfx/blocks/ash_log_top.png"    = { [Tex]::LogTop(0xB4AABF, 0xD8CBB0, 21) }
    "gfx/blocks/ash_leaves.png"     = { [Tex]::Leaves(0x8FA38E, 0xC2B3D6, 22, 0.5) }
    "gfx/blocks/snow_top.png"       = { [Tex]::SnowTop(23) }
    "gfx/blocks/snow_turf_side.png" = { [Tex]::FringeSide(0xEEF3FA, 24, $true) }
    "gfx/blocks/ice.png"            = { [Tex]::Ice(25) }
    "gfx/blocks/clay.png"           = { [Tex]::Clay(26) }
    "gfx/blocks/coal_ore.png"       = { [Tex]::Ore(0x7C8089, 0x26252A, 0x3E3C44, 4, 27, $false) }
    "gfx/blocks/iron_ore.png"       = { [Tex]::Ore(0x7C8089, 0xB0703F, 0xD9A27A, 4, 28, $false) }
    "gfx/blocks/gold_ore.png"       = { [Tex]::Ore(0x7C8089, 0xE2B33A, 0xFFF0A0, 3, 29, $false) }
    "gfx/blocks/azure_ore.png"      = { [Tex]::Ore(0x7C8089, 0x2E7FE0, 0xB8E4FF, 4, 30, $true) }
    "gfx/blocks/tall_grass.png"     = { [Tex]::TallGrass(31) }
    "gfx/blocks/emberbloom.png"     = { [Tex]::Flower(0xE5532E, 0xFFD24A, $false, 32) }
    "gfx/blocks/dewcup.png"         = { [Tex]::Flower(0x4F86E0, 0xDDF0FF, $true, 33) }
    "gfx/blocks/thornstalk.png"     = { [Tex]::Thornstalk(34) }
    "gfx/blocks/dry_shrub.png"      = { [Tex]::DryShrub(35) }
    "gfx/blocks/capmushroom.png"    = { [Tex]::Capmushroom(36) }
    "gfx/blocks/torch.png"          = { [Tex]::Torch() }
    "gfx/blocks/glass.png"          = { [Tex]::Glass() }
    "gfx/blocks/sun.png"            = { [Tex]::Sun() }
    "gfx/blocks/moon.png"           = { [Tex]::Moon() }
    "gfx/ui/heart_full.png"         = { [Tex]::Heart(2) }
    "gfx/ui/heart_half.png"         = { [Tex]::Heart(1) }
    "gfx/ui/heart_empty.png"        = { [Tex]::Heart(0) }
    "gfx/ui/bubble.png"             = { [Tex]::Bubble() }
    "gfx/blocks/mossy_rubble.png"   = { [Tex]::MossyRubble(5) }
    "gfx/blocks/cinderstone.png"    = { [Tex]::Cinderstone(41) }
    "gfx/blocks/weathered_planks.png" = { [Tex]::WeatheredPlanks(4) }
    "gfx/blocks/workbench_top.png"  = { [Tex]::WorkbenchTop() }
    "gfx/blocks/workbench_side.png" = { [Tex]::WorkbenchSide() }
    "gfx/blocks/kiln_top.png"       = { [Tex]::KilnTop() }
    "gfx/blocks/kiln_side.png"      = { [Tex]::KilnSide() }
    "gfx/blocks/kiln_front.png"     = { [Tex]::KilnFront($false) }
    "gfx/blocks/kiln_front_lit.png" = { [Tex]::KilnFront($true) }
    "gfx/blocks/crate_top.png"      = { [Tex]::CrateTop() }
    "gfx/blocks/crate_side.png"     = { [Tex]::CrateSide($false) }
    "gfx/blocks/crate_front.png"    = { [Tex]::CrateSide($true) }
    "gfx/items/stick.png"           = { [Tex]::Stick() }
    "gfx/items/coal.png"            = { [Tex]::Coal() }
    "gfx/items/charcoal.png"        = { [Tex]::Charcoal() }
    "gfx/items/iron_bar.png"        = { [Tex]::Bar(0xC9CDD4, 0xF2F4F7, 0x8A9099) }
    "gfx/items/gold_bar.png"        = { [Tex]::Bar(0xEDC24A, 0xFFF0A0, 0xB08418) }
    "gfx/items/azure.png"           = { [Tex]::Shard() }
    "gfx/items/bowl.png"            = { [Tex]::Bowl($false) }
    "gfx/items/broth.png"           = { [Tex]::Bowl($true) }
    "gfx/items/wildpear.png"        = { [Tex]::Wildpear() }
    "gfx/blocks/tilled_soil.png"    = { [Tex]::Tilled($false, 42) }
    "gfx/blocks/tilled_soil_wet.png" = { [Tex]::Tilled($true, 42) }
    "gfx/blocks/grain_1.png"        = { [Tex]::Grain(0, 43) }
    "gfx/blocks/grain_2.png"        = { [Tex]::Grain(1, 43) }
    "gfx/blocks/grain_3.png"        = { [Tex]::Grain(2, 43) }
    "gfx/blocks/grain_ripe.png"     = { [Tex]::Grain(3, 43) }
    "gfx/items/seeds.png"           = { [Tex]::Seeds() }
    "gfx/items/grain.png"           = { [Tex]::GrainBundle() }
    "gfx/items/dough.png"           = { [Tex]::Loaf($false) }
    "gfx/items/loaf.png"            = { [Tex]::Loaf($true) }
    "gfx/blocks/straw_bed_top.png"  = { [Tex]::StrawBed($true, 44) }
    "gfx/blocks/straw_bed_side.png" = { [Tex]::StrawBed($false, 44) }
}
# Tools: each material's colours (main, light, dark) on the four tool shapes.
$mats = [ordered]@{
    wood  = @(0xC09A62, 0xE0C08A, 0x7A5A36)
    stone = @(0x8A8E96, 0xB4B8BE, 0x5C5F66)
    iron  = @(0xD0D4DA, 0xFFFFFF, 0x9098A2)
    gold  = @(0xF2C94C, 0xFFF0A0, 0xB0841A)
    azure = @(0x4FA8F0, 0xBFE6FF, 0x2E6FB8)
}
foreach ($m in $mats.Keys) {
    foreach ($kind in @("pick", "axe", "shovel", "sword", "hoe")) {
        $c = $mats[$m]
        $pics["gfx/items/${m}_$kind.png"] = [scriptblock]::Create("[Tex]::Tool('$kind', $($c[0]), $($c[1]), $($c[2]))")
    }
}

foreach ($k in $pics.Keys) {
    if ($Only -and $k -notlike "*$Only*") { continue }
    $bmp = & $pics[$k]
    [Tex]::Save($bmp, $k)
}
Write-Output ("made " + $pics.Count + " pictures")
