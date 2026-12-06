# Adds placeholder house-interior art to gfx/tiles.png WITHOUT touching anything you've drawn:
# it only paints cells that are completely transparent (use -Force to repaint them anyway).
#
#   21 floor (planks)          22 interior wall          23 bed (transparent bg, drawn over the floor)
#   36 table (over floor)      37 dust (mess overlay)    38 clutter (mess overlay)    39 rug
#   43 doormat / exit (over floor)    44 shelf (over the wall)    45 potted plant (over floor)    46 note (over the wall)
#
# Run:  powershell -ExecutionPolicy Bypass -File apps/meadowvale/art/add_house_tiles.ps1 [-Force]
param([switch]$Force)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$AppDir = Split-Path -Parent $PSScriptRoot
$path = Join-Path $AppDir 'gfx\tiles.png'

$backupDir = Join-Path $PSScriptRoot 'backup'
New-Item -ItemType Directory -Force $backupDir | Out-Null
Copy-Item $path (Join-Path $backupDir ("tiles_before_house_{0:yyyyMMdd_HHmmss}.png" -f (Get-Date)))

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
# '.' = transparent; other chars looked up in $pal (keys are case-insensitive, so use distinct letters)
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

# ---- floor: purple-brown alien planks ----
if (Want 21) {
    Draw-Map 21 @(
        "AAAAAAAKBBBBBBBB","AAAAAAAKBBBBBBBB","AAAAHAAKBBBBBBBB","AAAAAAAKBBBBHBBB",
        "KKKKKKKKKKKKKKKK","BBBBBBBBBBBKAAAA","BBHBBBBBBBBKAAAA","BBBBBBBBBBBKAAAA",
        "BBBBBBBBBBBKAAHA","KKKKKKKKKKKKKKKK","AAAAKBBBBBBBBBBB","AAAAKBBBBBBBBBBB",
        "AHAAKBBBBBHBBBBB","AAAAKBBBBBBBBBBB","AAAAKBBBBBBBBBBB","KKKKKKKKKKKKKKKK"
    ) @{ A = (C 156 116 86); B = (C 140 102 76); H = (C 176 136 104); K = (C 108 78 62) }
}

# ---- interior wall: green panels with a trim at the bottom ----
if (Want 22) {
    Draw-Map 22 @(
        "GGGGGGGGGGGGGGGG","GLLLLLLGGLLLLLLG","GLGGGGLGGLGGGGLG","GLGGGGLGGLGGGGLG",
        "GLGGGGLGGLGGGGLG","GLGGGGLGGLGGGGLG","GLGGGGLGGLGGGGLG","GLGGGGLGGLGGGGLG",
        "GLGGGGLGGLGGGGLG","GLLLLLLGGLLLLLLG","GGGGGGGGGGGGGGGG","GGGGGGGGGGGGGGGG",
        "TTTTTTTTTTTTTTTT","TTTTTTTTTTTTTTTT","DDDDDDDDDDDDDDDD","KKKKKKKKKKKKKKKK"
    ) @{ G = (C 90 130 84); L = (C 112 156 104); T = (C 141 70 208); D = (C 100 50 150); K = $K }
}

# ---- bed (pillow at the top, blanket below) ----
if (Want 23) {
    Draw-Map 23 @(
        ".KKKKKKKKKKKKKK.",".KWWWWWWWWWWWWK.",".KWPPPPPPPPPPWK.",".KWPPPPPPPPPPWK.",
        ".KWWWWWWWWWWWWK.",".KBBBBBBBBBBBBK.",".KBLLBBBBBBLLBK.",".KBBBBBBBBBBBBK.",
        ".KBBBBLLLLBBBBK.",".KBBBBBBBBBBBBK.",".KBLLBBBBBBLLBK.",".KBBBBBBBBBBBBK.",
        ".KBBBBBBBBBBBBK.",".KKKKKKKKKKKKKK.",".KK..........KK.","................"
    ) @{ K = $K; W = (C 200 190 220); P = (C 240 235 250); B = (C 80 170 160); L = (C 120 210 196) }
}

# ---- table ----
if (Want 36) {
    Draw-Map 36 @(
        "................","................","................","..KKKKKKKKKKKK..",
        ".KTTTTTTTTTTTTK.",".KTHHTTTTTTTTTK.",".KTTTTTTTMTTTTK.",".KTTTTTTMMMTTTK.",
        ".KKKKKKKKKKKKKK.",".KDDDDDDDDDDDDK.","..KK........KK..","..KD........DK..",
        "..KD........DK..","..KD........DK..","..KK........KK..","................"
    ) @{ K = $K; T = (C 176 120 80); H = (C 210 160 110); D = (C 120 80 56); M = (C 90 240 230) }
}

# ---- dust (mess) ----
if (Want 37) {
    Draw-Map 37 @(
        "................","................","....D......D....","...DDD..........",
        "....D.....SSS...","..........SDS...","..SS.......S....",".SDSS...........",
        "..SS......D.....",".........DDD....","....D......D....","...DSD..........",
        "....D......SS...","...........S....","................","................"
    ) @{ D = (C 200 190 170); S = (C 150 140 128) }
}

# ---- clutter (mess): scattered junk ----
if (Want 38) {
    Draw-Map 38 @(
        "................","..KKKK..........","..KYYK.......K..","..KYYK......KRK.",
        "..KKKK.......KRK","..............K.","......KKKKK.....",".....KBBBBBK....",
        ".....KBBBBBK....","......KKKKK.....","..K.............",".KRK......KKK...",
        "..K......KYYYK..","..........KKK...","................","................"
    ) @{ K = $K; Y = (C 250 210 70); R = (C 240 90 80); B = (C 120 160 230) }
}

# ---- rug ----
if (Want 39) {
    Draw-Map 39 @(
        "RRRRRRRRRRRRRRRR","RYYYYYYYYYYYYYYR","RYRRRRRRRRRRRRYR","RYRMMMMMMMMMMRYR",
        "RYRMRRRRRRRRMRYR","RYRMRYYYYYYRMRYR","RYRMRYRRRRYRMRYR","RYRMRYRMMRYRMRYR",
        "RYRMRYRMMRYRMRYR","RYRMRYRRRRYRMRYR","RYRMRYYYYYYRMRYR","RYRMRRRRRRRRMRYR",
        "RYRMMMMMMMMMMRYR","RYRRRRRRRRRRRRYR","RYYYYYYYYYYYYYYR","RRRRRRRRRRRRRRRR"
    ) @{ R = (C 150 70 110); Y = (C 230 180 90); M = (C 110 50 90) }
}

# ---- doormat / exit (with a little arrow pointing out) ----
if (Want 43) {
    Draw-Map 43 @(
        "................","................","................","................",
        "..KKKKKKKKKKKK..","..KMMMMMMMMMMK..","..KMMMMAAMMMMK..","..KMMMMAAMMMMK..",
        "..KMMMMAAMMMMK..","..KMMAAAAAAMMK..","..KMMMAAAAMMMK..","..KMMMMAAMMMMK..",
        "..KMMMMMMMMMMK..","..KKKKKKKKKKKK..","................","................"
    ) @{ K = $K; M = (C 196 160 90); A = (C 250 240 200) }
}

# ---- shelf on the wall, with jars ----
if (Want 44) {
    Draw-Map 44 @(
        "................","................","...KK..KK...KK..","..KJJK.KCK.KGGK.",
        "..KJJK.KCK.KGGK.","..KJJK.KCK.KGGK.",".KKKKKKKKKKKKKK.",".KWWWWWWWWWWWWK.",
        ".KKKKKKKKKKKKKK.","..KK........KK..","................","................",
        "................","................","................","................"
    ) @{ K = $K; J = (C 250 210 70); C = (C 90 240 230); G = (C 240 90 80); W = (C 176 120 80) }
}

# ---- potted alien plant ----
if (Want 45) {
    Draw-Map 45 @(
        "......L...L.....",".....LDL.LDL....","..L..LDL.LDL..L.",".LDL..LDLDL..LDL",
        ".LDL...LDL...LDL","..LDL..LSL..LDL.","...LDL.LSL.LDL..","....LLLLSLLLL...",
        "........S.......","....KKKKKKKK....","....KPPPPPPK....","....KPHPPPPK....",
        ".....KPPPPK.....",".....KPPPPK.....",".....KKKKKK.....","................"
    ) @{ K = $K; L = (C 150 110 220); D = (C 100 70 170); S = (C 90 140 90); P = (C 200 110 80); H = (C 230 150 110) }
}

# ---- note pinned to the wall (the last farmer's farming guide) ----
if (Want 46) {
    Draw-Map 46 @(
        "................","......RR........","....KKRRKKKK....","....KPPPPPPK....",
        "....KPLLLLPK....","....KPPPPPPK....","....KPLLLPPK....","....KPPPPPPK....",
        "....KPLLLLPK....","....KPPPPPPK....","....KPLLPPPK....","....KPPPPPPK....",
        "....KKKKKKKK....","................","................","................"
    ) @{ K = $K; P = (C 240 230 200); L = (C 120 110 130); R = (C 240 90 80) }
}

$bmp.Save($path, [System.Drawing.Imaging.ImageFormat]::Png); $bmp.Dispose()
Write-Host ("Painted cells: " + ($script:painted -join ', '))
if ($script:skipped.Count) { Write-Host ("Skipped (already had art, use -Force to repaint): " + ($script:skipped -join ', ')) }
