# Builds meta/banner.png (256x128) and meta/icon.png (48x48) from the game's own sprite sheets.
# Reads gfx/tiles.png, gfx/chars.png and gfx/ui.png (never writes them). Backs up the current
# banner/icon to art/backup/ first. Rerun after changing sprites, then rebuild the CIA.
# Everything is laid out at 1x and scaled up with nearest-neighbour, so the pixels stay crisp.
param([string]$Title = "Meadowvale", [string]$OutDir = "")   # -OutDir: write somewhere else (no backup) to preview
Add-Type -AssemblyName System.Drawing
$app  = Split-Path -Parent $PSScriptRoot
$gfx  = Join-Path $app "gfx"
$meta = Join-Path $app "meta"
$bak  = Join-Path $PSScriptRoot "backup"
New-Item -ItemType Directory -Force $bak | Out-Null
$stamp = Get-Date -Format "yyyyMMdd_HHmmss"
if ($OutDir) { $meta = $OutDir } else {
foreach ($f in "banner.png", "icon.png") {
	$p = Join-Path $meta $f
	if (Test-Path $p) { Copy-Item $p (Join-Path $bak ("{0}_before_{1}.png" -f [IO.Path]::GetFileNameWithoutExtension($f), $stamp)) }
}
}

function Load-Sheet($name) {   # copy into memory so the PNG file isn't kept locked
	$b = [System.Drawing.Bitmap]::FromFile((Join-Path $gfx $name))
	$c = New-Object System.Drawing.Bitmap $b.Width, $b.Height, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
	$g = [System.Drawing.Graphics]::FromImage($c); $g.DrawImage($b, 0, 0, $b.Width, $b.Height); $g.Dispose(); $b.Dispose()
	return $c
}
$tiles = Load-Sheet "tiles.png"
$chars = Load-Sheet "chars.png"
$ui    = Load-Sheet "ui.png"

function Rgb($r, $g, $b) { [System.Drawing.Color]::FromArgb(255, $r, $g, $b) }
function New-Canvas($w, $h) {
	$bmp = New-Object System.Drawing.Bitmap $w, $h, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
	$g = [System.Drawing.Graphics]::FromImage($bmp)
	$g.InterpolationMode = 'NearestNeighbor'; $g.PixelOffsetMode = 'Half'; $g.CompositingMode = 'SourceOver'
	return @($bmp, $g)
}
function Draw-Cell($g, $sheet, [int]$cx, [int]$cy, [int]$x, [int]$y) {   # one 16x16 cell, cell coords -> pixel position
	$src = New-Object System.Drawing.Rectangle ($cx * 16), ($cy * 16), 16, 16
	$dst = New-Object System.Drawing.Rectangle $x, $y, 16, 16
	$g.DrawImage($sheet, $dst, $src, [System.Drawing.GraphicsUnit]::Pixel)
}
function Draw-Tile($g, $id, $x, $y)  { Draw-Cell $g $tiles ($id % 8) ([math]::Floor($id / 8)) $x $y }
# ui icon, fully opaque pixels only (skips the soft glow, which turns into a grey box on a dark sky)
function Draw-Icon($bmp, [int]$id, [int]$x, [int]$y, $rim = $null) {
	$cx = ($id % 8) * 16; $cy = [math]::Floor($id / 8) * 16
	for ($j = 0; $j -lt 16; $j++) { for ($i = 0; $i -lt 16; $i++) {
		$p = $ui.GetPixel($cx + $i, $cy + $j)
		if ($p.A -eq 255 -and ($x + $i) -ge 0 -and ($y + $j) -ge 0 -and ($x + $i) -lt $bmp.Width -and ($y + $j) -lt $bmp.Height) { $bmp.SetPixel($x + $i, $y + $j, $p) }
	} }
	if ($rim) {   # 1px rim just outside the opaque shape, so a dark icon still shows on a dark sky
		for ($j = -1; $j -le 16; $j++) { for ($i = -1; $i -le 16; $i++) {
			$px = $x + $i; $py = $y + $j
			if ($px -lt 0 -or $py -lt 0 -or $px -ge $bmp.Width -or $py -ge $bmp.Height) { continue }
			if ($i -ge 0 -and $j -ge 0 -and $i -lt 16 -and $j -lt 16 -and $ui.GetPixel($cx + $i, $cy + $j).A -eq 255) { continue }
			$edge = $false
			foreach ($d in @(@(1,0), @(-1,0), @(0,1), @(0,-1))) {
				$ni = $i + $d[0]; $nj = $j + $d[1]
				if ($ni -ge 0 -and $nj -ge 0 -and $ni -lt 16 -and $nj -lt 16 -and $ui.GetPixel($cx + $ni, $cy + $nj).A -eq 255) { $edge = $true }
			}
			if ($edge) { $bmp.SetPixel($px, $py, $rim) }
		} }
	}
}
# character c (0 player, 1 Mira, 2 Tobin, 3 Pip, 4 Wren), dir 0 down 1 left 2 right 3 up, frame 0 stand
function Draw-Char($g, $c, $dir, $x, $y) { Draw-Cell $g $chars ($c * 3) $dir $x $y }

function Fill-Sky($g, $w, $h, $top, $bot) {
	for ($y = 0; $y -lt $h; $y++) {
		$t = $y / [math]::Max(1, $h - 1)
		$col = Rgb ([int]($top.R + ($bot.R - $top.R) * $t)) ([int]($top.G + ($bot.G - $top.G) * $t)) ([int]($top.B + ($bot.B - $top.B) * $t))
		$br = New-Object System.Drawing.SolidBrush $col
		$g.FillRectangle($br, 0, $y, $w, 1); $br.Dispose()
	}
}
function Draw-Stars($bmp, $w, $h, $count, $seed) {
	$rng = New-Object System.Random $seed
	for ($i = 0; $i -lt $count; $i++) {
		$x = $rng.Next(0, $w); $y = $rng.Next(0, $h)
		$c = if ($rng.Next(0, 3) -eq 0) { Rgb 255 226 140 } else { Rgb 220 220 255 }
		$bmp.SetPixel($x, $y, $c)
	}
}
# Pixel text: rendered without anti-aliasing, then given a 1px dark outline and a drop shadow.
function Draw-Title($bmp, $text, $cx, $y, $size, $fill, $edge) {
	$w = $bmp.Width; $h = $bmp.Height
	$mask = New-Object System.Drawing.Bitmap $w, $h
	$mg = [System.Drawing.Graphics]::FromImage($mask)
	$mg.TextRenderingHint = [System.Drawing.Text.TextRenderingHint]::SingleBitPerPixelGridFit
	$font = New-Object System.Drawing.Font "Segoe UI", $size, ([System.Drawing.FontStyle]::Bold), ([System.Drawing.GraphicsUnit]::Pixel)
	$fmt = [System.Drawing.StringFormat]::GenericTypographic
	$sz = $mg.MeasureString($text, $font, 1000, $fmt)
	$mg.DrawString($text, $font, [System.Drawing.Brushes]::White, [float]($cx - $sz.Width / 2), [float]$y, $fmt)
	$mg.Dispose(); $font.Dispose()
	$on = New-Object 'bool[,]' $w, $h
	for ($yy = 0; $yy -lt $h; $yy++) { for ($xx = 0; $xx -lt $w; $xx++) { $on[$xx, $yy] = $mask.GetPixel($xx, $yy).A -gt 0 } }
	$mask.Dispose()
	for ($yy = 0; $yy -lt $h; $yy++) {   # outline + 1px shadow below/right
		for ($xx = 0; $xx -lt $w; $xx++) {
			if ($on[$xx, $yy]) { continue }
			$near = $false
			for ($dy = -1; $dy -le 2 -and -not $near; $dy++) {
				for ($dx = -1; $dx -le 1; $dx++) {
					$sx = $xx - $dx; $sy = $yy - $dy
					if ($sx -ge 0 -and $sy -ge 0 -and $sx -lt $w -and $sy -lt $h -and $on[$sx, $sy]) { $near = $true; break }
				}
			}
			if ($near) { $bmp.SetPixel($xx, $yy, $edge) }
		}
	}
	for ($yy = 0; $yy -lt $h; $yy++) { for ($xx = 0; $xx -lt $w; $xx++) { if ($on[$xx, $yy]) { $bmp.SetPixel($xx, $yy, $fill) } } }
}
function Save-Scaled($bmp, $k, $path) {
	$out = New-Object System.Drawing.Bitmap ($bmp.Width * $k), ($bmp.Height * $k), ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
	$g = [System.Drawing.Graphics]::FromImage($out)
	$g.InterpolationMode = 'NearestNeighbor'; $g.PixelOffsetMode = 'Half'
	$g.DrawImage($bmp, 0, 0, $out.Width, $out.Height); $g.Dispose()
	$out.Save($path, [System.Drawing.Imaging.ImageFormat]::Png); $out.Dispose()
}

# Tile ids (see the enum in source/game.h)
$GRASS = 0; $FLOWERS = 1; $PATH = 2; $LAVA0 = 4; $LAVA1 = 5; $TREE = 7; $ROCK = 8; $FENCE = 9
$WALL = 11; $WINDOW = 12; $DOOR = 13; $ROOF = 14; $EAVE = 15; $TILLED = 17; $WET = 18
$ICON_EARTH = 11   # ui.png row 1, col 3
$skyTop = Rgb 10 10 26; $skyBot = Rgb 46 38 78
$gold = Rgb 255 216 107; $ink = Rgb 26 20 40; $earthRim = Rgb 96 150 230

# ---- Banner: 128x64 at 1x -> 256x128 ----------------------------------------------------------
# Left: a small house with Earth rising over it. Middle: the farm. Right: Wren fishing at a lava stream.
$c = New-Canvas 128 64; $b = $c[0]; $g = $c[1]
Fill-Sky $g 128 32 $skyTop $skyBot
Draw-Stars $b 128 30 26 7
for ($x = 0; $x -lt 128; $x += 16) { Draw-Tile $g $GRASS $x 32; Draw-Tile $g $GRASS $x 48 }
Draw-Tile $g $FLOWERS 32 48
foreach ($x in 0, 16) { Draw-Tile $g $ROOF $x 16; Draw-Tile $g $EAVE $x 24 }
Draw-Tile $g $WINDOW 0 40; Draw-Tile $g $DOOR 16 40
Draw-Tile $g $PATH 16 56
Draw-Tile $g $TREE 34 18
foreach ($i in 0..2) {
	$x = 52 + $i * 16
	Draw-Tile $g $TILLED $x 34; Draw-Tile $g (24 + $i * 4 + 2) $x 34
	Draw-Tile $g $WET $x 48;    Draw-Tile $g (24 + $i * 4 + 3) $x 48
}
Draw-Tile $g $LAVA0 112 32; Draw-Tile $g $LAVA1 112 48
Draw-Char $g 0 0 36 40     # the player, between house and farm
Draw-Char $g 3 0 3 48      # Pip, outside the house
Draw-Char $g 4 0 97 42     # Wren, by the lava
$g.Dispose()
Draw-Icon $b $ICON_EARTH 8 1 $earthRim
Draw-Title $b $Title 82 2 14 $gold $ink
Save-Scaled $b 2 (Join-Path $meta "banner.png")
$b.Dispose()

# ---- Icon: 24x24 at 1x -> 48x48 ----------------------------------------------------------------
# A ripe star crop on tilled soil, Earth hanging in the night sky behind it.
$c = New-Canvas 24 24; $b = $c[0]; $g = $c[1]
Fill-Sky $g 24 24 $skyTop $skyBot
Draw-Stars $b 24 14 6 3
Draw-Tile $g $TILLED -4 17; Draw-Tile $g $TILLED 12 17
Draw-Tile $g 27 8 3
$g.Dispose()
Draw-Icon $b $ICON_EARTH -5 -5 $earthRim
Save-Scaled $b 2 (Join-Path $meta "icon.png")
$b.Dispose()

$tiles.Dispose(); $chars.Dispose(); $ui.Dispose()
Write-Output "Wrote meta/banner.png and meta/icon.png (old ones backed up to art/backup/)."
