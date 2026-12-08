# Draws the placeholder loading picture, gfx/loading.png: two 96x64 frames side by side (192x64), each drawing 64 wide
# in the middle of its frame (the user asked for more width room for frame 2, 2026-12-07).
#   frame 1: the stranger's head looking down, covering his eyes with big black hands
#   frame 2: looking up a little, at you, with his hands behind his head
# Paint over it freely (any size; keep the frames side by side and equally wide, and set loading_frames in
# romfs/ui.txt if you add more). Running this again overwrites the PNG.
# Usage: powershell -ExecutionPolicy Bypass -File tools\make_loading.ps1
Add-Type -AssemblyName System.Drawing
$out = Join-Path (Split-Path $PSScriptRoot -Parent) "gfx\loading.png"

$W = 64                  # the drawing's size (and the frame's height)
$FW = 96                 # each frame's width
$pad = ($FW - $W) / 2    # the drawing's left edge inside its frame
$bmp = New-Object System.Drawing.Bitmap (2 * $FW), $W, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
$g = [System.Drawing.Graphics]::FromImage($bmp)
$g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::None
$g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::Half
$g.Clear([System.Drawing.Color]::Transparent)

function Col([string]$hex) { return [System.Drawing.ColorTranslator]::FromHtml("#" + $hex) }
$line = Col "000000"     # outlines
$body = Col "0E0A14"     # the stranger (as in gfx/objects/stranger.png)
$hand = Col "050308"     # his hands, a little blacker...
$rim  = Col "4A3D66"     # ...with a faint violet edge so they read against his face
$eye  = Col "F0ECFF"     # his pale eyes

# An ellipse with a 1-pixel outline. ox = the frame's left edge.
function Oval([int]$ox, [int]$x, [int]$y, [int]$w, [int]$h, $fill, $edge) {
	$g.FillEllipse((New-Object System.Drawing.SolidBrush $edge), $ox + $x - 1, $y - 1, $w + 2, $h + 2)
	$g.FillEllipse((New-Object System.Drawing.SolidBrush $fill), $ox + $x, $y, $w, $h)
}
function Poly([int]$ox, [int[]]$pts, $fill, $edge) {
	$p = @()
	for ($i = 0; $i -lt $pts.Length; $i += 2) { $p += New-Object System.Drawing.Point ($ox + $pts[$i]), $pts[$i + 1] }
	$g.FillPolygon((New-Object System.Drawing.SolidBrush $fill), [System.Drawing.Point[]]$p)
	$g.DrawPolygon((New-Object System.Drawing.Pen $edge, 1), [System.Drawing.Point[]]$p)
}
function Box([int]$ox, [int]$x, [int]$y, [int]$w, [int]$h, $fill, $edge) {
	$g.FillRectangle((New-Object System.Drawing.SolidBrush $edge), $ox + $x - 1, $y, $w + 2, $h)
	$g.FillRectangle((New-Object System.Drawing.SolidBrush $fill), $ox + $x, $y, $w, $h)
}

# ---- frame 1: head bowed, hands over the eyes ---------------------------------------------------
$o = $pad
Oval $o 6 54 52 22 $body $line          # shoulders (cut off by the frame)
Box  $o 27 46 10 12 $body $line         # neck
Oval $o 18 24 28 30 $body $line         # face, lower: he is looking down
Oval $o 9 20 46 13 $body $line          # hat brim, seen from above (tilted toward you)
Poly $o @(30, 5, 34, 5, 42, 25, 22, 25) $body $line   # hat crown
Box  $o 15 48 10 16 $hand $rim          # wrists, going down out of the picture
Box  $o 39 48 10 16 $hand $rim
foreach ($side in 0, 1) {               # two big hands over the eyes, fingers up
	$px = if ($side -eq 0) { 11 } else { 31 }
	Oval $o $px 34 22 18 $hand $rim     # palm
	foreach ($k in 0..3) {
		$fx = $px + 1 + 5 * $k
		$fy = 26 + [Math]::Abs(1.5 - $k) * 2
		Oval $o $fx ([int]$fy) 5 13 $hand $rim
	}
	$tx = if ($side -eq 0) { $px + 19 } else { $px - 2 }   # thumb, along the bottom toward the nose
	Oval $o $tx 42 6 9 $hand $rim
}

# ---- frame 2: looking up at you, hands behind the head ------------------------------------------
$o = $FW + $pad
Poly $o @(22, 30, 2, 18, 1, 26, 6, 44, 22, 46) $body $line     # left arm, the elbow out to the side
Poly $o @(42, 30, 62, 18, 63, 26, 58, 44, 42, 46) $body $line  # right arm
foreach ($k in 0..2) {                  # fingertips showing past the back of his head
	Oval $o (12 + $k) (20 + 5 * $k) 9 6 $hand $rim
	Oval $o (43 - $k) (20 + 5 * $k) 9 6 $hand $rim
}
Oval $o 6 52 52 24 $body $line          # shoulders
Box  $o 27 44 10 12 $body $line         # neck
Oval $o 18 18 28 32 $body $line         # face, higher: chin up
Oval $o 10 13 44 8 $body $line          # hat brim, seen from below (thinner)
Poly $o @(31, 0, 33, 0, 41, 15, 23, 15) $body $line   # hat crown
foreach ($ex in 23, 35) {               # pale eyes, looking at you
	Oval $o $ex 27 6 5 $eye $line
	$g.FillRectangle((New-Object System.Drawing.SolidBrush $line), $o + $ex + 2, 28, 2, 2)   # pupils, a little up
}

$g.Dispose()
$bmp.Save($out, [System.Drawing.Imaging.ImageFormat]::Png)
$bmp.Dispose()
Write-Output "wrote $out"
