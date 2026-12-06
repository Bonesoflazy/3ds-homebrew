# Adds placeholder art for the festival update to gfx/tiles.png WITHOUT touching anything you've drawn:
# it only paints cells that are completely transparent (use -Force to repaint them anyway).
#
#   57 lantern post (map 'L'; transparent background, grass is drawn underneath)
#   58 stage planks (map '+'; opaque, a whole tile)
#   59 Star-shard   60 Painted Pebble   61 Blue Ribbon   62 Derby Trophy        (items.txt icons)
#
# Run:  powershell -ExecutionPolicy Bypass -File apps/meadowvale/art/add_festival_tiles.ps1 [-Force]
param([switch]$Force)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$AppDir = Split-Path -Parent $PSScriptRoot
$path = Join-Path $AppDir 'gfx\tiles.png'

$backupDir = Join-Path $PSScriptRoot 'backup'
New-Item -ItemType Directory -Force $backupDir | Out-Null
Copy-Item $path (Join-Path $backupDir ("tiles_before_festival_{0:yyyyMMdd_HHmmss}.png" -f (Get-Date)))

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

if (Want 57) {   # lantern post
    Draw-Map 57 @(
        "................", "......KKKK......", ".....KYYYYK.....", ".....KYWWYK.....",
        ".....KYWWYK.....", ".....KYYYYK.....", "......KKKK......", ".......KK.......",
        ".......BK.......", ".......BK.......", ".......BK.......", ".......BK.......",
        ".......BK.......", ".......BK.......", "......KBBK......", ".....KKKKKK....."
    ) @{ K = $K; Y = (C 250 200 90); W = (C 255 245 200); B = (C 140 90 55) }
}
if (Want 58) {   # stage planks (opaque)
    Draw-Map 58 @(
        "LLLLLLLLLLLLLLLL", "PPPPPPPPPPPPPPPP", "PPNPPPPPPPPPPNPP", "PPPPPPPPPPPPPPPP",
        "DDDDDDDDDDDDDDDD", "LLLLLLLLLLLLLLLL", "PPPPPPDPPPPPPPPP", "PPPPPPDPPPPPPPPP",
        "PPPPPPDPPPPPPPPP", "DDDDDDDDDDDDDDDD", "LLLLLLLLLLLLLLLL", "PPPPPPPPPPPPDPPP",
        "PPNPPPPPPPPPDPPP", "PPPPPPPPPPPPDPPP", "DDDDDDDDDDDDDDDD", "LLLLLLLLLLLLLLLL"
    ) @{ L = (C 200 150 95); P = (C 176 120 70); D = (C 120 78 44); N = (C 90 70 60) }
}
if (Want 59) {   # Star-shard
    Draw-Map 59 @(
        "................", "................", ".......K........", "......KYK.......",
        "......KYK.......", "..KKKKYWYKKKK...", "..KYYYWWWYYYK...", "...KKYWWWYKK....",
        "....KYYWYYK.....", "....KYKKKYK.....", "...KYK...KYK....", "...KK.....KK....",
        "................", "................", "................", "................"
    ) @{ K = $K; Y = (C 250 220 120); W = (C 255 255 230) }
}
if (Want 60) {   # Painted Pebble
    Draw-Map 60 @(
        "................", "................", "................", "................",
        "................", ".....KKKKKK.....", "...KKRRRRRRKK...", "..KGGGGGGGGGGK..",
        "..KBBBBBBBBBBK..", "..KGYYGGYYGGGK..", "...KKGGGGGGKK...", ".....KKKKKK.....",
        "................", "................", "................", "................"
    ) @{ K = $K; G = (C 130 128 138); R = (C 230 80 90); B = (C 90 160 240); Y = (C 250 210 80) }
}
if (Want 61) {   # Blue Ribbon (rosette)
    Draw-Map 61 @(
        "................", ".....KKKKKK.....", "....KBBBBBBK....", "...KBBLLLLBBK...",
        "...KBLWWWWLBK...", "...KBLWWWWLBK...", "...KBBLLLLBBK...", "....KBBBBBBK....",
        ".....KBKKBK.....", "....KBBK.KBK....", "....KBK...KBK...", "...KBBK...KBBK..",
        "...KKK.....KKK..", "................", "................", "................"
    ) @{ K = $K; B = (C 60 110 220); L = (C 120 170 250); W = (C 245 245 255) }
}
if (Want 62) {   # Derby Trophy
    Draw-Map 62 @(
        "................", "..KKKKKKKKKKKK..", "KKKGGGGGGGGHGKKK", "KGKGGGGGGGGHGKGK",
        "KGKGGGGGGGGHGKGK", ".KKGGGGGGGGHGKK.", "...KGGGGGGHGK...", "....KGGGGGGK....",
        ".....KKGGKK.....", "......KGGK......", "......KGGK......", ".....KKGGKK.....",
        "....KDDDDDDK....", "....KDDDDDDK....", "...KKKKKKKKKK...", "................"
    ) @{ K = $K; G = (C 240 190 60); H = (C 255 240 170); D = (C 110 80 60) }
}

$bmp.Save($path, [System.Drawing.Imaging.ImageFormat]::Png); $bmp.Dispose()
Write-Host ("Painted cells: " + ($script:painted -join ', '))
if ($script:skipped.Count) { Write-Host ("Skipped (already had art, use -Force to repaint): " + ($script:skipped -join ', ')) }
