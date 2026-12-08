# Makes Crappy Crafty's HOME Menu icon (meta/icon.png, 48x48), banner picture (meta/banner.png, 256x128) and banner
# sound (meta/banner.wav), from the block pictures in gfx/blocks/. Run tools/make_textures.ps1 first.
# Run from Git Bash:  powershell -ExecutionPolicy Bypass -File tools/make_meta.ps1

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
Add-Type -AssemblyName System.Drawing

function Load([string]$name) { [System.Drawing.Image]::FromFile((Join-Path $root "gfx/blocks/$name.png")) }

# A block drawn at an angle: top face, left face (darker), right face (darkest). s = half the cube's width.
function Draw-Cube($g, [int]$cx, [int]$cy, [int]$s, $top, $side) {
    $g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::NearestNeighbor
    $g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::Half
    $h = [int]($s / 2)
    # DrawImage with 3 points: top-left, top-right, bottom-left of the destination parallelogram.
    $pTop = [System.Drawing.Point[]]@((New-Object System.Drawing.Point ($cx - $s), ($cy - $h)), (New-Object System.Drawing.Point $cx, ($cy - 2 * $h)), (New-Object System.Drawing.Point $cx, $cy))
    $g.DrawImage($top, $pTop)
    $pL = [System.Drawing.Point[]]@((New-Object System.Drawing.Point ($cx - $s), ($cy - $h)), (New-Object System.Drawing.Point $cx, $cy), (New-Object System.Drawing.Point ($cx - $s), ($cy - $h + $s)))
    $g.DrawImage($side, $pL)
    $shadeL = New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::FromArgb(50, 0, 0, 0))
    $g.FillPolygon($shadeL, [System.Drawing.Point[]]@($pL[0], $pL[1], (New-Object System.Drawing.Point $cx, ($cy + $s)), $pL[2]))
    $pR = [System.Drawing.Point[]]@((New-Object System.Drawing.Point $cx, $cy), (New-Object System.Drawing.Point ($cx + $s), ($cy - $h)), (New-Object System.Drawing.Point $cx, ($cy + $s)))
    $g.DrawImage($side, $pR)
    $shadeR = New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::FromArgb(100, 0, 0, 0))
    $g.FillPolygon($shadeR, [System.Drawing.Point[]]@($pR[0], $pR[1], (New-Object System.Drawing.Point ($cx + $s), ($cy - $h + $s)), $pR[2]))
}

$turfTop = Load "turf_top"; $turfSide = Load "turf_side"; $stone = Load "stone"; $ore = Load "azure_ore"
$logSide = Load "log_side"; $logTop = Load "log_top"; $leaves = Load "leaves"

# Icon: a turf block over a stone block with a blue seam showing, on a dusk gradient.
$icon = New-Object System.Drawing.Bitmap 48, 48
$g = [System.Drawing.Graphics]::FromImage($icon)
$bg = New-Object System.Drawing.Drawing2D.LinearGradientBrush (New-Object System.Drawing.Point 0, 0), (New-Object System.Drawing.Point 0, 48), ([System.Drawing.Color]::FromArgb(255, 58, 72, 120)), ([System.Drawing.Color]::FromArgb(255, 22, 20, 34))
$g.FillRectangle($bg, 0, 0, 48, 48)
Draw-Cube $g 24 34 15 $ore $ore
Draw-Cube $g 24 19 15 $turfTop $turfSide
$icon.Save((Join-Path $root "meta/icon.png"))

# Banner: a little hillside of blocks and a tree, the name underneath.
$ban = New-Object System.Drawing.Bitmap 256, 128
$g = [System.Drawing.Graphics]::FromImage($ban)
$bg = New-Object System.Drawing.Drawing2D.LinearGradientBrush (New-Object System.Drawing.Point 0, 0), (New-Object System.Drawing.Point 0, 128), ([System.Drawing.Color]::FromArgb(255, 150, 196, 236)), ([System.Drawing.Color]::FromArgb(255, 232, 160, 110))
$g.FillRectangle($bg, 0, 0, 256, 128)
$s = 14
foreach ($p in @(@(78, 92, 0), @(106, 106, 0), @(134, 92, 0), @(106, 78, 1), @(162, 106, 2), @(190, 92, 0), @(162, 78, 0))) {
    if ($p[2] -eq 2) { Draw-Cube $g $p[0] $p[1] $s $ore $ore } else { Draw-Cube $g $p[0] $p[1] $s $turfTop $turfSide }
}
Draw-Cube $g 106 50 $s $logTop $logSide
Draw-Cube $g 106 22 $s $leaves $leaves
Draw-Cube $g 92 36 $s $leaves $leaves
Draw-Cube $g 120 36 $s $leaves $leaves
$font = New-Object System.Drawing.Font "Segoe UI", 15, ([System.Drawing.FontStyle]::Bold)
$g.TextRenderingHint = [System.Drawing.Text.TextRenderingHint]::AntiAliasGridFit
$shadow = New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::FromArgb(160, 30, 20, 30))
foreach ($line in @(@("Crappy", 10), @("Crafty", 34))) {
    $g.DrawString($line[0], $font, $shadow, 162, $line[1] + 2)
    $g.DrawString($line[0], $font, [System.Drawing.Brushes]::White, 160, $line[1])
}
$ban.Save((Join-Path $root "meta/banner.png"))

# Banner sound: three soft plucked notes going down into a low one (about 1.6 s, 22050 Hz mono).
$rate = 22050; $len = [int]($rate * 1.6)
$samples = New-Object double[] $len
$notes = @(@(0.00, 659.3), @(0.18, 523.3), @(0.36, 392.0), @(0.60, 196.0))
foreach ($n in $notes) {
    $start = [int]($n[0] * $rate); $f = $n[1]
    for ($i = 0; $i -lt ($len - $start); $i++) {
        $t = $i / $rate
        $env = [math]::Exp(-$t * 4.0) * [math]::Min(1.0, $t * 200)
        $v = [math]::Sin(2 * [math]::PI * $f * $t) * 0.6 + [math]::Sin(4 * [math]::PI * $f * $t) * 0.2 * [math]::Exp(-$t * 8)
        $samples[$start + $i] += $v * $env * 0.35
    }
}
$ms = New-Object System.IO.MemoryStream
$w = New-Object System.IO.BinaryWriter $ms
$w.Write([System.Text.Encoding]::ASCII.GetBytes("RIFF")); $w.Write([int](36 + $len * 2)); $w.Write([System.Text.Encoding]::ASCII.GetBytes("WAVEfmt "))
$w.Write([int]16); $w.Write([int16]1); $w.Write([int16]1); $w.Write([int]$rate); $w.Write([int]($rate * 2)); $w.Write([int16]2); $w.Write([int16]16)
$w.Write([System.Text.Encoding]::ASCII.GetBytes("data")); $w.Write([int]($len * 2))
foreach ($v in $samples) { $w.Write([int16][math]::Max(-32767, [math]::Min(32767, [math]::Round($v * 32767)))) }
[System.IO.File]::WriteAllBytes((Join-Path $root "meta/banner.wav"), $ms.ToArray())
Write-Output "made meta/icon.png, meta/banner.png, meta/banner.wav"
