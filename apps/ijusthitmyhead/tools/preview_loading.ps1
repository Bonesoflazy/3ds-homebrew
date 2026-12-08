# Makes gfx/loading_preview.gif: the loading picture (gfx/loading.png) moving the way the game shows it, using the
# loading_* settings in romfs/ui.txt (frames, seconds per frame, wobble, scale). Run it after painting the sheet to
# see it without building the game:
#   powershell -ExecutionPolicy Bypass -File tools\preview_loading.ps1
# Optional: -Back RRGGBB for the colour behind it (default: ui.txt loading_back, or grey for "sky").
# Needs ffmpeg on the PATH. The preview is only for looking at; the game doesn't use it.
param([string]$Back = "")
Add-Type -AssemblyName System.Drawing
if (-not (Get-Command ffmpeg -ErrorAction SilentlyContinue)) {
	Write-Output "ffmpeg isn't installed (or isn't on the PATH). Install it with: winget install Gyan.FFmpeg"
	exit 1
}
$app = Split-Path $PSScriptRoot -Parent
$sheetPath = Join-Path $app "gfx\loading.png"
$out = Join-Path $app "gfx\loading_preview.gif"

# ui.txt's settings (the game's defaults if a line is missing).
$set = @{ loading_frames = "2"; loading_seconds = "0.5"; loading_wobble = "7"; loading_wobble_seconds = "2";
          loading_scale = "2"; loading_back = "sky" }
foreach ($line in Get-Content (Join-Path $app "romfs\ui.txt")) {
	if ($line -match '^\s*(loading_[a-z_]+)\s*=\s*([^#\s]+)') { $set[$matches[1]] = $matches[2] }
}
$inv = [System.Globalization.CultureInfo]::InvariantCulture
$frames = [Math]::Max(1, [int]$set.loading_frames)
$secs   = [double]::Parse($set.loading_seconds, $inv)
$wobble = [double]::Parse($set.loading_wobble, $inv)
$wsecs  = [double]::Parse($set.loading_wobble_seconds, $inv)
$scale  = [double]::Parse($set.loading_scale, $inv)
if (-not $Back) { $Back = if ($set.loading_back -match '^[0-9A-Fa-f]{6}$') { $set.loading_back } else { "474747" } }

# A length that loops cleanly: a whole number of rocks that is also (nearly) a whole number of frame cycles.
$cycle = $frames * $secs
$len = $wsecs * 2
for ($n = 1; $n -le 24; $n++) {
	$r = $n * $wsecs / $cycle
	if ([Math]::Abs($r - [Math]::Round($r)) -lt 0.02 -and $n * $wsecs -ge 3) { $len = $n * $wsecs; break }
}
$count = [int][Math]::Round($len * 30)

$img = New-Object System.Drawing.Bitmap $sheetPath
$fw = [int][Math]::Floor($img.Width / $frames); $fh = $img.Height
$bg = [System.Drawing.ColorTranslator]::FromHtml("#" + $Back)
$tmp = Join-Path $env:TEMP "ijhh_loading_preview"
if (Test-Path $tmp) { Get-ChildItem $tmp -Filter "f*.png" | Remove-Item -Force }
New-Item -ItemType Directory -Force $tmp | Out-Null
for ($i = 0; $i -lt $count; $i++) {
	$t = $i / 30.0
	$f = [int][Math]::Floor($t / $secs) % $frames
	$angle = $wobble * [Math]::Sin(2 * [Math]::PI * $t / $wsecs)
	$bmp = New-Object System.Drawing.Bitmap 400, 240          # the top screen
	$g = [System.Drawing.Graphics]::FromImage($bmp)
	$g.Clear($bg)
	$g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::NearestNeighbor
	$g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::Half
	$g.TranslateTransform(200, 120)
	$g.RotateTransform([float]$angle)
	$g.ScaleTransform([float]$scale, [float]$scale)
	$src = New-Object System.Drawing.Rectangle ($f * $fw), 0, $fw, $fh
	$dst = New-Object System.Drawing.Rectangle ([int](-$fw / 2)), ([int](-$fh / 2)), $fw, $fh
	$g.DrawImage($img, $dst, $src, [System.Drawing.GraphicsUnit]::Pixel)
	$g.Dispose()
	$bmp.Save((Join-Path $tmp ("f{0:D3}.png" -f $i)), [System.Drawing.Imaging.ImageFormat]::Png)
	$bmp.Dispose()
}
$img.Dispose()

# Twice the screen's size, crisp pixels. The old preview goes first, so a failure can't leave it looking current.
if (Test-Path $out) { Remove-Item $out -Force }
& ffmpeg -hide_banner -loglevel error -y -framerate 30 -i (Join-Path $tmp "f%03d.png") `
	-vf "scale=800:480:flags=neighbor,split[a][b];[a]palettegen=max_colors=128[p];[b][p]paletteuse=dither=none" -loop 0 $out
Get-ChildItem $tmp -Filter "f*.png" | Remove-Item -Force
if (-not (Test-Path $out)) { Write-Output "ffmpeg couldn't write $out"; exit 1 }
Write-Output "wrote $out ($([Math]::Round($len, 2)) s loop)"
