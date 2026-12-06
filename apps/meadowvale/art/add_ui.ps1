# Creates / fills in gfx/ui.png, the UI skin, WITHOUT touching anything you've drawn: it only paints cells that are
# completely transparent (use -Force to repaint them anyway). 128x64, a grid of 16x16 cells, 8 per row.
#
# Row 0 = boxes. Each is drawn "9-slice" at 2x: the 4x4 corners stay as drawn, the 8-px edges and the 8x8 middle
# stretch to fit, so keep edges/middle plain (or a pattern that still looks fine stretched).
#    0 dialogue/menu box   1 name tag   2 selected option   3 bottom-screen panel
#    4 slot   5 selected slot   6 warning header   7 reputation bar
# Row 1 = icons (drawn as-is, at 1x, except the cursor which covers a whole tile at 2x):
#    8 "A" bubble   9 "more text" arrow   10 Sun   11 Earth (the game is set on Earth's Moon)   12 tile cursor   13 coin
#
# Run:  powershell -ExecutionPolicy Bypass -File apps/meadowvale/art/add_ui.ps1 [-Force]
param([switch]$Force)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$AppDir = Split-Path -Parent $PSScriptRoot
$path = Join-Path $AppDir 'gfx\ui.png'

$bmp = New-Object System.Drawing.Bitmap 128, 64, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
if (Test-Path $path) {
    $backupDir = Join-Path $PSScriptRoot 'backup'
    New-Item -ItemType Directory -Force $backupDir | Out-Null
    Copy-Item $path (Join-Path $backupDir ("ui_{0:yyyyMMdd_HHmmss}.png" -f (Get-Date)))
    $src = [System.Drawing.Bitmap]::FromFile($path)
    $g = [System.Drawing.Graphics]::FromImage($bmp); $g.DrawImage($src, 0, 0, $src.Width, $src.Height); $g.Dispose(); $src.Dispose()
}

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
# A rounded box: 1-px border (2 px on screen), cut corners, optional shade along the inside bottom
function Panel([int]$id, $border, $fill, $shade) {
    if (-not (Want $id)) { return }
    $p = CellXY $id
    for ($y = 0; $y -lt 16; $y++) { for ($x = 0; $x -lt 16; $x++) {
        $ex = ($x -eq 0 -or $x -eq 15); $ey = ($y -eq 0 -or $y -eq 15)
        if ($ex -and $ey) { continue }                                     # cut corner
        $c = $fill
        if ($ex -or $ey) { $c = $border }
        elseif (($x -eq 1 -or $x -eq 14) -and ($y -eq 1 -or $y -eq 14)) { $c = $border }   # round the inside corner
        elseif ($shade -and $y -eq 14) { $c = $shade }
        $bmp.SetPixel($p[0] + $x, $p[1] + $y, $c)
    } }
}

$K = C 34 28 40; $Paper = C 255 250 235; $Gold = C 250 214 110

# ---- row 0: boxes ----
Panel 0 $K $Paper (C 228 218 196)                       # dialogue / menu box
Panel 1 $K $Gold (C 214 172 70)                         # name tag
Panel 2 (C 214 172 70) $Gold $null                      # selected option
Panel 3 (C 90 96 120) (C 24 26 38) $null                # bottom-screen panel
Panel 4 (C 90 96 120) (C 50 54 74) $null                # slot
Panel 5 $Gold (C 70 64 96) $null                        # selected slot
Panel 6 (C 190 120 50) (C 240 170 80) $null             # warning header
Panel 7 $K (C 52 46 62) $null                           # reputation bar background

# ---- row 1: icons ----
if (Want 8) {
    Draw-Map 8 @(
        "................", ".....KKKKKK.....", "...KKPPPPPPKK...", "..KPPPPPPPPPPK..",
        "..KPPPPKKPPPPK..", ".KPPPPKPPKPPPPK.", ".KPPPPKPPKPPPPK.", ".KPPPPKKKKPPPPK.",
        ".KPPPPKPPKPPPPK.", ".KPPPPKPPKPPPPK.", "..KPPPPPPPPPPK..", "..KPPPPPPPPPPK..",
        "...KKPPPPPPKK...", ".....KKKKKK.....", "................", "................"
    ) @{ K = $K; P = $Paper }
}
if (Want 9) {
    Draw-Map 9 @(
        "................", "................", "................", "................",
        "..KKKKKKKKKKKK..", "...KKKKKKKKKK...", "....KKKKKKKK....", ".....KKKKKK.....",
        "......KKKK......", ".......KK.......", "................", "................",
        "................", "................", "................", "................"
    ) @{ K = $K }
}
if (Want 10) {
    Draw-Map 10 @(
        "................", ".......Y........", "..Y....Y....Y...", "...Y.......Y....",
        "......OOOO......", ".....OYYYYO.....", "....OYYHHYYO....", ".YY.OYHHHHYO.YY.",
        "....OYYHHYYO....", ".....OYYYYO.....", "......OOOO......", "...Y.......Y....",
        "..Y....Y....Y...", ".......Y........", "................", "................"
    ) @{ Y = (C 255 200 60); O = (C 230 150 40); H = (C 255 240 160) }
}
if (Want 11) {
    Draw-Map 11 @(
        "................", ".....MMMMM......", "...MMMMHM.......", "..MMMMH.........",
        "..MMMH..........", ".MMMMH..........", ".MMMH...........", ".MMMH...........",
        ".MMMH...........", ".MMMMH..........", "..MMMH........M.", "..MMMMHH....MM..",
        "...MMMMMMMMMM...", ".....MMMMMM.....", "................", "................"
    ) @{ M = (C 230 230 250); H = (C 170 170 210) }
}
if (Want 12) {
    Draw-Map 12 @(
        "CCCC........CCCC", "C..............C", "C..............C", "C..............C",
        "................", "................", "................", "................",
        "................", "................", "................", "................",
        "C..............C", "C..............C", "C..............C", "CCCC........CCCC"
    ) @{ C = $Paper }
}
if (Want 13) {
    Draw-Map 13 @(
        "................", "................", ".....KKKKKK.....", "....KGGGGGGK....",
        "...KGGHHGGGDK...", "...KGHGGGGGDK...", "...KGHGGDGGDK...", "...KGHGGDGGDK...",
        "...KGGGGDGGDK...", "...KGGGGGGGDK...", "....KDDDDDDK....", ".....KKKKKK.....",
        "................", "................", "................", "................"
    ) @{ K = $K; G = $Gold; H = (C 255 245 200); D = (C 200 150 50) }
}

$bmp.Save($path, [System.Drawing.Imaging.ImageFormat]::Png); $bmp.Dispose()
Write-Host ("Painted cells: " + ($script:painted -join ', '))
if ($script:skipped.Count) { Write-Host ("Skipped (already had art, use -Force to repaint): " + ($script:skipped -join ', ')) }
