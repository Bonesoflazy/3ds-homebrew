# Adds placeholder farming art to gfx/tiles.png WITHOUT touching anything you've drawn:
# it only paints cells that are completely transparent (use -Force to repaint them anyway).
#
#   16 farmland (untilled)   17 tilled soil   18 watered soil   19 farm gate (closed)   20 overgrown rubble
#   24-27 Starroot     stages: seed, sprout, growing, ripe   (crop art has a transparent background;
#   28-31 Glowberry                                            the game draws it on top of the soil)
#   32-35 Lava Pepper
#   40-42 seed packets (inventory icons) for Starroot, Glowberry, Lava Pepper
#
# Run:  powershell -ExecutionPolicy Bypass -File apps/meadowvale/art/add_farm_tiles.ps1 [-Force]
param([switch]$Force)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$AppDir = Split-Path -Parent $PSScriptRoot
$path = Join-Path $AppDir 'gfx\tiles.png'

# Back up first
$backupDir = Join-Path $PSScriptRoot 'backup'
New-Item -ItemType Directory -Force $backupDir | Out-Null
Copy-Item $path (Join-Path $backupDir ("tiles_before_farm_{0:yyyyMMdd_HHmmss}.png" -f (Get-Date)))

# Load into an editable 32-bit bitmap (and release the file so we can overwrite it)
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
        $p = CellXY $id   # clear it so -Force repaints cleanly
        for ($y = 0; $y -lt 16; $y++) { for ($x = 0; $x -lt 16; $x++) { $bmp.SetPixel($p[0] + $x, $p[1] + $y, [System.Drawing.Color]::Transparent) } }
        $script:painted += $id; return $true
    }
    $script:skipped += $id; return $false
}
# Text pixel map: '.' = transparent, other chars looked up in $pal (keys are case-insensitive, so use distinct letters)
function Draw-Map([int]$id, [string[]]$rows, $pal) {
    $p = CellXY $id
    for ($y = 0; $y -lt 16; $y++) {
        if ($rows[$y].Length -ne 16) { throw "cell $id row $y has length $($rows[$y].Length)" }
        for ($x = 0; $x -lt 16; $x++) {
            $ch = [string]$rows[$y][$x]
            if ($ch -eq '.') { continue }
            $bmp.SetPixel($p[0] + $x, $p[1] + $y, $pal[$ch])
        }
    }
}
function Fill-Noise([int]$id, $base, $specks, [int]$seed, $rowColor) {
    $p = CellXY $id; $rng = New-Object System.Random $seed
    for ($y = 0; $y -lt 16; $y++) { for ($x = 0; $x -lt 16; $x++) {
        $c = $base; $r = $rng.NextDouble(); $acc = 0.0
        foreach ($s in $specks) { $acc += $s[1]; if ($r -lt $acc) { $c = $s[0]; break } }
        if ($rowColor) { $rc = & $rowColor $y; if ($rc) { $c = $rc } }
        $bmp.SetPixel($p[0] + $x, $p[1] + $y, $c)
    } }
}

$K = C 34 28 40

# ---- soil ----
if (Want 16) { Fill-Noise 16 (C 112 92 98) @(@((C 96 78 84), 0.14), @((C 132 112 116), 0.10)) 161 $null }
if (Want 17) { Fill-Noise 17 (C 98 78 86) @(@((C 86 68 76), 0.10)) 171 { param($y) if ($y % 4 -eq 2) { C 70 54 64 } elseif ($y % 4 -eq 3) { C 120 100 106 } } }
if (Want 18) { Fill-Noise 18 (C 66 56 82) @(@((C 58 50 74), 0.10)) 181 { param($y) if ($y % 4 -eq 2) { C 46 40 64 } elseif ($y % 4 -eq 3) { C 84 74 104 } } }

# ---- gate (closed; drawn over the path) ----
if (Want 19) {
    Draw-Map 19 @(
        "................",
        "................",
        "................",
        ".KK..........KK.",
        "KWWK........KWWK",
        "KWWKKKKKKKKKKWWK",
        "KWWKWKWKKWKWKWWK",
        "KWWKWKWKKWKWKWWK",
        "KWWKKKKYYKKKKWWK",
        "KWWKWKWYYWKWKWWK",
        "KWWKWKWKKWKWKWWK",
        "KWWKKKKKKKKKKWWK",
        "KWWK........KWWK",
        "KWWK........KWWK",
        "KKKK........KKKK",
        "................"
    ) @{ K = $K; W = (C 110 150 90); Y = (C 250 210 70) }
}

# ---- overgrown rubble (drawn over farmland until the field is leased) ----
if (Want 20) {
    Draw-Map 20 @(
        "................",
        "..KK.......G....",
        ".KRRK.....GG....",
        ".KRRK......G.G..",
        "..KK........GG..",
        "................",
        "......G.........",
        ".....GG...KKK...",
        "....G.G..KRRRK..",
        "..........KRRK..",
        "..G........KK...",
        ".GG.G...........",
        "................",
        "...KKK.....G....",
        "..KRRRK...GG....",
        "...KKK.........."
    ) @{ K = $K; R = (C 120 118 128); G = (C 90 160 80) }
}

# ---- crops: 4 growth stages each. L leaf, D dark leaf, S stem, F fruit/seed, H fruit highlight, M soil mound ----
$stages = @(
    @(  # 0: seeds in a mound
        "................", "................", "................", "................",
        "................", "................", "................", "................",
        "................", "................",
        ".....MMMMMM.....",
        "....MMFMMFMM....",
        "....MMMMMMMM....",
        "................", "................", "................"
    ),
    @(  # 1: sprout
        "................", "................", "................", "................",
        "................", "................", "................",
        "......LL.LL.....",
        ".....LDDLDDL....",
        "......LLSLL.....",
        "........S.......",
        ".....MMMSMMM....",
        "....MMMMMMMM....",
        "................", "................", "................"
    ),
    @(  # 2: growing
        "................", "................", "................",
        ".......LL.......",
        "......LDDL......",
        "..LL...SS...LL..",
        ".LDDL..S...LDDL.",
        ".LLDDL.S..LDDLL.",
        "...LLDLS.LDLL...",
        ".....LLSLL......",
        ".......S........",
        ".....MMSMMM.....",
        "....MMMMMMMM....",
        "................", "................", "................"
    ),
    @(  # 3: ripe
        "................",
        "......FF........",
        ".....FHFF.......",
        ".....FFFL.......",
        "......LDDL..FF..",
        "..LL...SS..FHFF.",
        ".LDDL..S...FFFL.",
        "FFLDDL.S..LDDLL.",
        "FHFLLDLS.LDLL...",
        ".FF..LLSLL......",
        ".......S........",
        ".....MMSMMM.....",
        "....MMMMMMMM....",
        "................", "................", "................"
    )
)
$mound = C 84 66 76
$crops = @(
    @{ L = (C 70 200 180);  D = (C 40 140 130); S = (C 50 150 120); F = (C 250 220 80);  H = (C 255 250 190); M = $mound },  # Starroot
    @{ L = (C 150 110 220); D = (C 100 70 170); S = (C 90 140 90);  F = (C 90 240 230);  H = (C 220 255 255); M = $mound },  # Glowberry
    @{ L = (C 60 120 60);   D = (C 40 84 40);   S = (C 70 100 50);  F = (C 255 80 30);   H = (C 255 200 120); M = $mound }   # Lava Pepper
)
for ($c = 0; $c -lt 3; $c++) {
    for ($s = 0; $s -lt 4; $s++) {
        $id = 24 + $c * 4 + $s
        if (Want $id) { Draw-Map $id $stages[$s] $crops[$c] }
    }
}

# ---- seed packets (inventory icons) ----
$packet = @(
    "................",
    "...KKKKKKKKKK...",
    "...KPPPPPPPPK...",
    "...KPPPPPPPPK...",
    "...KPPFFFFPPK...",
    "...KPFFHFFFPK...",
    "...KPFFFFFFPK...",
    "...KPPFFFFPPK...",
    "...KPPPLLPPPK...",
    "...KPPPPPPPPK...",
    "...KPKKPKKPPK...",
    "...KPPPPPPPPK...",
    "...KKKKKKKKKK...",
    "................",
    "................",
    "................"
)
for ($c = 0; $c -lt 3; $c++) {
    $id = 40 + $c
    if (Want $id) { Draw-Map $id $packet @{ K = $K; P = (C 235 225 200); F = $crops[$c].F; H = $crops[$c].H; L = $crops[$c].L } }
}

$bmp.Save($path, [System.Drawing.Imaging.ImageFormat]::Png); $bmp.Dispose()
Write-Host ("Painted cells: " + ($script:painted -join ', '))
if ($script:skipped.Count) { Write-Host ("Skipped (already had art, use -Force to repaint): " + ($script:skipped -join ', ')) }
