# Adds placeholder art for the daytime update to gfx/tiles.png WITHOUT touching anything you've drawn:
# it only paints cells that are completely transparent (use -Force to repaint them anyway).
#
#   47 moon-mites (drawn over a crop)
#   48 Moon Crystal   49 Meteorite Chip   50 Glow Lichen   51 Earth Trinket      (forage)
#   52 Magma Minnow   53 Ember Eel        54 Cinder Carp                         (lava fish)
#   55 Gerald's Pebble                                                           (special)
#   56 fishing bobber (floats on the lava; keep it centred in the cell)
# All of these need transparent backgrounds. Item icons are whatever items.txt says (icon = N).
#
# Run:  powershell -ExecutionPolicy Bypass -File apps/meadowvale/art/add_daytime_tiles.ps1 [-Force]
param([switch]$Force)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$AppDir = Split-Path -Parent $PSScriptRoot
$path = Join-Path $AppDir 'gfx\tiles.png'

$backupDir = Join-Path $PSScriptRoot 'backup'
New-Item -ItemType Directory -Force $backupDir | Out-Null
Copy-Item $path (Join-Path $backupDir ("tiles_before_daytime_{0:yyyyMMdd_HHmmss}.png" -f (Get-Date)))

$src = [System.Drawing.Bitmap]::FromFile($path)
$bmp = New-Object System.Drawing.Bitmap $src.Width, $src.Height, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
$g = [System.Drawing.Graphics]::FromImage($bmp); $g.DrawImage($src, 0, 0, $src.Width, $src.Height); $g.Dispose(); $src.Dispose()

function C([int]$r, [int]$g, [int]$b) { [System.Drawing.Color]::FromArgb(255, $r, $g, $b) }
function CellXY([int]$id) { ,@((($id % 8) * 16), ([math]::Floor($id / 8) * 16)) }
function Cell-IsEmpty([int]$id) {
    $p = CellXY $id
    for ($y = 0; $y -lt 16; $y++) { for ($x = 0; $x -lt 16; $x++) { if ($bmp.GetPixel($p[0] + $x, $p[1] + $y).A -ne 0) { return $false } } }
    return $true
}
$script:painted = @(); $script:skipped = @()
function Want([int]$id) {
    if ($Force -or (Cell-IsEmpty $id)) {
        $p = CellXY $id
        for ($y = 0; $y -lt 16; $y++) { for ($x = 0; $x -lt 16; $x++) { $bmp.SetPixel($p[0] + $x, $p[1] + $y, [System.Drawing.Color]::Transparent) } }
        $script:painted += $id; return $true
    }
    $script:skipped += $id; return $false
}
function Draw-Map([int]$id, [string[]]$rows, $pal) {
    $p = CellXY $id
    if ($rows.Count -ne 16) { throw "cell $id has $($rows.Count) rows" }
    for ($y = 0; $y -lt 16; $y++) {
        if ($rows[$y].Length -ne 16) { throw "cell $id row $y has length $($rows[$y].Length)" }
        for ($x = 0; $x -lt 16; $x++) {
            $ch = [string]$rows[$y][$x]
            if ($ch -eq '.') { continue }
            $bmp.SetPixel($p[0] + $x, $p[1] + $y, $pal[$ch])
        }
    }
}
$K = C 34 28 40

if (Want 47) {   # moon-mites: little purple bugs scattered over the plant
    Draw-Map 47 @(
        "................", "..PP........PP..", ".PWPP......PPWP.", ".PPPP......PPPP.",
        "..PP..........P.", "................", "......PP........", ".....PWPP.......",
        ".....PPPP.......", "......PP........", "................", "..PP......PP....",
        ".PPWP....PWPP...", ".PPPP....PPPP...", "..PP......PP....", "................"
    ) @{ P = (C 170 60 200); W = (C 255 255 255) }
}
if (Want 48) {   # Moon Crystal
    Draw-Map 48 @(
        "................", ".......K........", "......KCK.......", "......KCHK......",
        "..K...KCHK......", ".KCK.KCCHK..K...", ".KCHKKCCHK.KCK..", ".KCHKKCCHKKCHK..",
        ".KCCKKCCCKKCHK..", "..KCKKCCCKKCCK..", "..KCCKCCCKKCK...", "...KKKKKKKKK....",
        "..KGGGGGGGGGK...", "...KKKKKKKKK....", "................", "................"
    ) @{ K = $K; C = (C 90 220 240); H = (C 220 255 255); G = (C 110 108 117) }
}
if (Want 49) {   # Meteorite Chip
    Draw-Map 49 @(
        "................", "................", "................", ".....KKKKK......",
        "...KKRRDRRKK....", "..KRRDDRRDRRK...", "..KRDOORRDDRK...", ".KRRDROORRDRRK..",
        ".KRDRRROORRDRK..", ".KRRDRRRRORRRK..", "..KRRDDRRRORK...", "..KKRRRDRRRKK...",
        "....KKKKKKKK....", "................", "................", "................"
    ) @{ K = $K; R = (C 70 62 72); D = (C 50 44 54); O = (C 255 130 40) }
}
if (Want 50) {   # Glow Lichen
    Draw-Map 50 @(
        "................", "................", "................", "................",
        "....GG....GG....", "...GLLG..GLLG...", "...GLLGG.GLLG...", "....GGLLGGGG....",
        "..GG.GLLLG..GG..", ".GLLGGLLLLGGLLG.", ".GLLLGLLLLGLLLG.", "..GGGDDDDDDGGG..",
        "...DDDDDDDDDD...", "................", "................", "................"
    ) @{ G = (C 60 160 80); L = (C 170 255 140); D = (C 70 62 72) }
}
if (Want 51) {   # Earth Trinket: a tiny Earth snow globe
    Draw-Map 51 @(
        "................", ".....KKKKKK.....", "....KWWWWWWK....", "...KWBBGBBBWK...",
        "...KWBGGGBBWK...", "...KWBBGBBGWK...", "...KWBBBBGGWK...", "...KWWBBBBWWK...",
        "....KWWWWWWK....", ".....KKKKKK.....", "....KRRRRRRK....", "...KRRYRRYRRK...",
        "...KRRRRRRRRK...", "....KKKKKKKK....", "................", "................"
    ) @{ K = $K; W = (C 220 235 250); B = (C 70 130 230); G = (C 80 180 90); R = (C 170 60 60); Y = (C 250 214 110) }
}
if (Want 52) {   # Magma Minnow
    Draw-Map 52 @(
        "................", "................", "................", "................",
        "................", "......KKKK......", "....KKOOOOK..KK.", "...KOOYYOOOKKOK.",
        "..KOWKOOOOOOOOK.", "..KOOOOYYOOKKOK.", "...KOOOOOOK..KK.", "....KKKKKKK.....",
        "................", "................", "................", "................"
    ) @{ K = $K; O = (C 255 130 40); Y = (C 255 220 90); W = (C 255 255 255) }
}
if (Want 53) {   # Ember Eel
    Draw-Map 53 @(
        "................", "................", "................", "...KKK..........",
        "..KRRRK.........", ".KRWKRRK........", ".KRRRRRK........", "..KKRRRK...KKK..",
        "....KRRRK.KRRRK.", ".....KRRRKRRORK.", "......KRRRROORK.", ".......KRRROK...",
        "........KKKK....", "................", "................", "................"
    ) @{ K = $K; R = (C 220 60 40); O = (C 255 160 60); W = (C 255 255 255) }
}
if (Want 54) {   # Cinder Carp
    Draw-Map 54 @(
        "................", "................", "................", "......KKKKK.....",
        "....KKDDDDDKK...", "...KDDODDDDDDK.K", "..KDWKDDDODDDKKK", "..KDDDDDDDDDDDDK",
        "..KDDDODDDODDKKK", "...KDDDDDDDDDK.K", "....KKDDODDKK...", "......KKKKK.....",
        "................", "................", "................", "................"
    ) @{ K = $K; D = (C 80 50 50); O = (C 255 140 40); W = (C 255 255 255) }
}
if (Want 55) {   # Gerald's Pebble (a tiny, smug rock)
    Draw-Map 55 @(
        "................", "................", "................", "................",
        "................", "......KKKK......", ".....KGGHGK.....", "....KGGGGGGK....",
        "....KGKGGKGK....", "....KGGGGGGK....", "....KGGKKGGK....", ".....KGGGGK.....",
        "......KKKK......", "................", "................", "................"
    ) @{ K = $K; G = (C 140 138 150); H = (C 200 200 210) }
}
if (Want 56) {   # bobber (centred)
    Draw-Map 56 @(
        "................", "................", "................", "................",
        ".......KK.......", "......KWWK......", ".....KWWWWK.....", ".....KRRRRK.....",
        ".....KRRRRK.....", "......KRRK......", ".......KK.......", "................",
        "................", "................", "................", "................"
    ) @{ K = $K; W = (C 250 250 245); R = (C 230 60 50) }
}

$bmp.Save($path, [System.Drawing.Imaging.ImageFormat]::Png); $bmp.Dispose()
Write-Host ("Painted cells: " + ($script:painted -join ', '))
if ($script:skipped.Count) { Write-Host ("Skipped (already had art, use -Force to repaint): " + ($script:skipped -join ', ')) }
