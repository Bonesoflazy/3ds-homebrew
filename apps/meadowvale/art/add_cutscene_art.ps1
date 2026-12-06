# Creates gfx/cutscene.png (256x256), the sprite sheet for drawn cutscene scenes (backdrops), with placeholder art.
# Like the other art scripts it never paints over your work: it only fills areas that are completely transparent
# (use -Force to repaint them anyway), and backs the sheet up to art/backup/ first if it already exists.
#
#   Moon   160x160 at (0,0)     drawn 2x: the big Moon across both screens
#   Earth   40x40  at (160,0)   drawn 2x
#   Sun     24x24  at (208,0)   drawn 2x
#   The rest of the sheet is free. The positions are in gfx.c (gfx_load) if you move things.
#
# Run:  powershell -ExecutionPolicy Bypass -File apps/meadowvale/art/add_cutscene_art.ps1 [-Force]
param([switch]$Force)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$AppDir = Split-Path -Parent $PSScriptRoot
$path = Join-Path $AppDir 'gfx\cutscene.png'

$bmp = New-Object System.Drawing.Bitmap 256, 256, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
if (Test-Path $path) {
    $backupDir = Join-Path $PSScriptRoot 'backup'
    New-Item -ItemType Directory -Force $backupDir | Out-Null
    Copy-Item $path (Join-Path $backupDir ("cutscene_before_{0:yyyyMMdd_HHmmss}.png" -f (Get-Date)))
    $src = [System.Drawing.Bitmap]::FromFile($path)
    $g = [System.Drawing.Graphics]::FromImage($bmp); $g.DrawImage($src, 0, 0, 256, 256); $g.Dispose(); $src.Dispose()
}

function C([int]$r, [int]$g, [int]$b) { [System.Drawing.Color]::FromArgb(255, $r, $g, $b) }
$script:painted = @(); $script:skipped = @()
function Want([string]$name, [int]$x0, [int]$y0, [int]$w, [int]$h) {
    if (-not $Force) {
        for ($y = 0; $y -lt $h; $y++) { for ($x = 0; $x -lt $w; $x++) {
            if ($bmp.GetPixel($x0 + $x, $y0 + $y).A -ne 0) { $script:skipped += $name; return $false }
        } }
    }
    for ($y = 0; $y -lt $h; $y++) { for ($x = 0; $x -lt $w; $x++) { $bmp.SetPixel($x0 + $x, $y0 + $y, [System.Drawing.Color]::Transparent) } }
    $script:painted += $name
    return $true
}
$bayer = @(0.0, 0.5, 0.75, 0.25)   # 2x2 ordered dither
function Dither([int]$x, [int]$y) { $bayer[($y % 2) * 2 + ($x % 2)] }
$K = C 34 28 40

# Light comes from the upper left (and a little towards you)
$L = @(-0.45, -0.7, 0.55); $len = [math]::Sqrt($L[0]*$L[0] + $L[1]*$L[1] + $L[2]*$L[2]); $L = $L | ForEach-Object { $_ / $len }

# ---- Moon ----
if (Want 'moon' 0 0 160 160) {
    $pal = @((C 52 50 62), (C 80 78 92), (C 110 108 122), (C 142 140 152), (C 176 174 186), (C 210 208 218), (C 234 232 238))
    $craters = @(@(48, 40, 11), @(104, 30, 7), @(120, 70, 13), @(70, 96, 9), @(36, 84, 6), @(96, 120, 10), @(58, 132, 5),
                 @(128, 110, 6), @(82, 60, 5), @(26, 60, 4), @(110, 48, 4), @(44, 112, 7), @(140, 86, 4))
    for ($y = 0; $y -lt 160; $y++) { for ($x = 0; $x -lt 160; $x++) {
        $dx = ($x - 79.5) / 79.5; $dy = ($y - 79.5) / 79.5; $d2 = $dx*$dx + $dy*$dy
        if ($d2 -gt 1) { continue }
        if ([math]::Sqrt($d2) * 79.5 -gt 78.6) { $bmp.SetPixel($x, $y, $K); continue }
        $nz = [math]::Sqrt(1 - $d2)
        $lit = 0.5 + 0.5 * ($dx*$L[0] + $dy*$L[1] + $nz*$L[2])   # soft "wrapped" light, no hard edge
        $b = 0.22 + 0.62 * $lit
        # dark "seas"
        $m = [math]::Sin($x*0.07 + 1) * [math]::Sin($y*0.05 + 2) + 0.6 * [math]::Sin(($x + $y)*0.04)
        if ($m -gt 0.55) { $b *= 0.78 }
        foreach ($c in $craters) {
            $cx = $x - $c[0]; $cy = $y - $c[1]; $cd = [math]::Sqrt($cx*$cx + $cy*$cy)
            if ($cd -le $c[2]) {
                if ($cd -gt $c[2] - 1.6) { if (($cx + $cy) -lt 0) { $b *= 0.72 } else { $b *= 1.18 } }   # rim: shadowed edge faces the light
                else { $b *= 0.86 }
            }
        }
        $i = [int][math]::Floor($b * 6.2 + (Dither $x $y) * 0.9)
        if ($i -lt 0) { $i = 0 } elseif ($i -gt 6) { $i = 6 }
        $bmp.SetPixel($x, $y, $pal[$i])
    } }
}

# ---- Earth ----
if (Want 'earth' 160 0 40 40) {
    $ocean = @((C 22 44 110), (C 34 72 160), (C 52 110 210), (C 96 160 240))
    $land  = @((C 34 80 50), (C 60 130 70), (C 100 172 88), (C 150 200 110))
    $sand  = @((C 110 90 60), (C 160 138 90), (C 200 178 120), (C 226 210 150))
    $cloud = @((C 150 160 190), (C 200 208 228), (C 236 240 250), (C 255 255 255))
    for ($y = 0; $y -lt 40; $y++) { for ($x = 0; $x -lt 40; $x++) {
        $dx = ($x - 19.5) / 19.5; $dy = ($y - 19.5) / 19.5; $d2 = $dx*$dx + $dy*$dy
        if ($d2 -gt 1) { continue }
        if ([math]::Sqrt($d2) * 19.5 -gt 18.7) { $bmp.SetPixel(160 + $x, $y, (C 150 205 255)); continue }   # thin bright atmosphere
        $nz = [math]::Sqrt(1 - $d2)
        $lit = [math]::Max(0, $dx*$L[0] + $dy*$L[1] + $nz*$L[2])
        $b = 0.25 + 0.75 * $lit
        $f = [math]::Sin($x*0.35 + 0.5) * [math]::Sin($y*0.28 + 1.3) + 0.5 * [math]::Sin(($x - $y)*0.22 + 2)
        $cl = [math]::Sin($y*0.62 + [math]::Sin($x*0.3)*2.2) * [math]::Sin($x*0.21 + $y*0.13 + 1)
        $pal = $ocean
        if ($f -gt 0.45) { if ($f -gt 0.95) { $pal = $sand } else { $pal = $land } }
        if ($cl -gt 0.6 -or $y -lt 3 -or $y -gt 36) { $pal = $cloud }
        $i = [int][math]::Floor($b * 3.6 + (Dither $x $y) * 0.8)
        if ($i -lt 0) { $i = 0 } elseif ($i -gt 3) { $i = 3 }
        $bmp.SetPixel(160 + $x, $y, $pal[$i])
    } }
}

# ---- Sun ----
if (Want 'sun' 208 0 24 24) {
    for ($y = 0; $y -lt 24; $y++) { for ($x = 0; $x -lt 24; $x++) {
        $d = [math]::Sqrt(($x - 11.5)*($x - 11.5) + ($y - 11.5)*($y - 11.5)) / 11.5
        if ($d -gt 1) { continue }
        if ($d -lt 0.55)     { $col = C 255 252 232 }
        elseif ($d -lt 0.85) { $col = C 255 236 160 }
        else                 { $col = C 252 196 84 }
        $bmp.SetPixel(208 + $x, $y, $col)
    } }
}

$bmp.Save($path, [System.Drawing.Imaging.ImageFormat]::Png); $bmp.Dispose()
Write-Host ("Painted: " + ($script:painted -join ', '))
if ($script:skipped.Count) { Write-Host ("Skipped (already has art, use -Force to repaint): " + ($script:skipped -join ', ')) }
