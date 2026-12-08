param(
    [string]$Action,          # launch | shot | hold | tap | stop | quiet
    [string]$Script = "",     # for quiet: a test script (see crappycrafty's source/input.c)
    [string]$App = "",        # for quiet: the app's SD folder name (sdmc:/3ds/<App>)
    [int]$TimeoutSec = 120,
    [string]$Rom = "",
    [string]$Out = "",
    [string]$Keys = "",       # for hold: comma list of virtual-key names, e.g. "Up" or "Left,Q"
    [int]$Ms = 500,
    [int]$X = 0,              # for tap: bottom-screen (touch) coordinates, 0-319 and 0-239
    [int]$Y = 0
)
Add-Type -AssemblyName System.Drawing
Add-Type -AssemblyName System.Windows.Forms
Add-Type @"
using System;
using System.Runtime.InteropServices;
public class W {
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int c);
  [DllImport("user32.dll")] public static extern void keybd_event(byte vk, byte scan, uint flags, UIntPtr extra);
  [DllImport("user32.dll")] public static extern uint MapVirtualKey(uint code, uint type);
  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
  [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
  [DllImport("user32.dll")] public static extern void mouse_event(uint flags, int dx, int dy, uint data, UIntPtr extra);
  public struct RECT { public int L, T, R, B; }
  [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
  [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
  public struct STARTUPINFO { public int cb; public string r, d, t; public int x, y, w, h, cx, cy, fill, flags; public short show, r2; public IntPtr r3, i, o, e; }
  public struct PROCINFO { public IntPtr hp, ht; public int pid, tid; }
  [DllImport("kernel32.dll", CharSet = CharSet.Unicode)] public static extern bool CreateProcess(string app, string cmd, IntPtr pa, IntPtr ta, bool inherit, uint flags, IntPtr env, string dir, ref STARTUPINFO si, out PROCINFO pi);
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern IntPtr CreateDesktop(string name, IntPtr dev, IntPtr mode, int flags, uint access, IntPtr sa);
  // Starts a program on its own hidden desktop (made here, never shown), minimized and not activated, so its
  // windows can never come in front of the user's: Windows only shows the input desktop.
  public static int StartQuiet(string exe, string args) {
    IntPtr desk = CreateDesktop("claude_emu", IntPtr.Zero, IntPtr.Zero, 0, 0x10000000, IntPtr.Zero);   // GENERIC_ALL; kept open
    STARTUPINFO si = new STARTUPINFO(); si.cb = Marshal.SizeOf(si); si.flags = 1; si.show = 7;
    if (desk != IntPtr.Zero) si.d = "WinSta0" + (char)92 + "claude_emu";
    PROCINFO pi; if (!CreateProcess(exe, "\"" + exe + "\" " + args, IntPtr.Zero, IntPtr.Zero, false, 0, IntPtr.Zero, null, ref si, out pi)) return 0;
    return pi.pid;
  }
}
"@
[W]::SetProcessDPIAware() | Out-Null
$exe = "$env:LOCALAPPDATA\Programs\Azahar\azahar.exe"

function Get-Win {
    $p = Get-Process azahar -ErrorAction SilentlyContinue | Where-Object { $_.MainWindowHandle -ne 0 } | Select-Object -First 1
    if (-not $p) { throw "Azahar window not found" }
    return $p
}

switch ($Action) {
    "quiet" {
        # Runs a test script in the game without touching the user's screen: the script goes to the emulated SD
        # card, Azahar starts minimized and unfocused, the game plays the script (its own input, screenshots
        # as BMPs), quits at the end; then Azahar is closed and the shots become PNGs in -Out (a folder).
        $sd = "$env:APPDATA\Azahar\sdmc\3ds\$App"
        Get-Process azahar -ErrorAction SilentlyContinue | Stop-Process -Force
        Start-Sleep -Milliseconds 500
        New-Item -ItemType Directory -Force "$sd\shots" | Out-Null
        Remove-Item "$sd\shots\*.bmp", "$sd\autotest.log" -ErrorAction SilentlyContinue
        Copy-Item $Script "$sd\autotest.txt" -Force
        $fg = [W]::GetForegroundWindow()
        $procId = [W]::StartQuiet($exe, "`"$Rom`"")
        if ($procId -eq 0) { throw "couldn't start Azahar" }
        $stole = ""
        $t0 = Get-Date
        while (((Get-Date) - $t0).TotalSeconds -lt $TimeoutSec) {
            Start-Sleep -Milliseconds 200
            $now = [W]::GetForegroundWindow(); $owner = 0
            [W]::GetWindowThreadProcessId($now, [ref]$owner) | Out-Null
            if ($owner -eq $procId -and -not $stole) {
                # Azahar came to the front: put it back down (minimized, not activated) and note when.
                [W]::ShowWindow($now, 7) | Out-Null
                $stole = "yes, at {0:N1} s" -f ((Get-Date) - $t0).TotalSeconds
            }
            if ((Test-Path "$sd\autotest.log") -and (Select-String -Path "$sd\autotest.log" -Pattern "  end$" -Quiet)) { break }
        }
        Get-Process -Id $procId -ErrorAction SilentlyContinue | Stop-Process -Force
        if (-not $stole) { $stole = "no" }
        if ($Out) {
            New-Item -ItemType Directory -Force $Out | Out-Null
            Get-ChildItem "$sd\shots\*.bmp" -ErrorAction SilentlyContinue | ForEach-Object {
                $b = [System.Drawing.Bitmap]::FromFile($_.FullName)
                $b.Save((Join-Path $Out ($_.BaseName + ".png")), [System.Drawing.Imaging.ImageFormat]::Png)
                $b.Dispose()
            }
        }
        if (Test-Path "$sd\autotest.log") { Get-Content "$sd\autotest.log" } else { Write-Output "no log (did the game start?)" }
        Write-Output ("seconds: {0:N0}  took focus: {1}" -f ((Get-Date) - $t0).TotalSeconds, $stole)
    }
    "launch" {
        Get-Process azahar -ErrorAction SilentlyContinue | Stop-Process -Force
        Start-Process $exe -ArgumentList "`"$Rom`""
        Write-Output "launched"
    }
    "stop" {
        Get-Process azahar -ErrorAction SilentlyContinue | Stop-Process -Force
        Write-Output "stopped"
    }
    "shot" {
        $p = Get-Win
        [W]::ShowWindow($p.MainWindowHandle, 9) | Out-Null
        [W]::SetForegroundWindow($p.MainWindowHandle) | Out-Null
        Start-Sleep -Milliseconds 300
        $r = New-Object W+RECT
        [W]::GetWindowRect($p.MainWindowHandle, [ref]$r) | Out-Null
        $w = $r.R - $r.L; $h = $r.B - $r.T
        $bmp = New-Object System.Drawing.Bitmap($w, $h)
        $g = [System.Drawing.Graphics]::FromImage($bmp)
        $g.CopyFromScreen($r.L, $r.T, 0, 0, $bmp.Size)
        $g.Dispose()
        $bmp.Save($Out, [System.Drawing.Imaging.ImageFormat]::Png)
        $bmp.Dispose()
        Write-Output "shot $w x $h -> $Out ; title: $($p.MainWindowTitle)"
    }
    "tap" {
        # Finds the bottom screen in the window (its size follows the window), then clicks at (X, Y) on it.
        $p = Get-Win
        [W]::ShowWindow($p.MainWindowHandle, 9) | Out-Null
        [W]::SetForegroundWindow($p.MainWindowHandle) | Out-Null
        Start-Sleep -Milliseconds 250
        $r = New-Object W+RECT
        [W]::GetWindowRect($p.MainWindowHandle, [ref]$r) | Out-Null
        $w = $r.R - $r.L; $h = $r.B - $r.T
        $bmp = New-Object System.Drawing.Bitmap($w, $h)
        $g = [System.Drawing.Graphics]::FromImage($bmp)
        $g.CopyFromScreen($r.L, $r.T, 0, 0, $bmp.Size)
        $g.Dispose()
        function Lit($px) { return ($px.R + $px.G + $px.B) -gt 24 }
        # The bottom screen: the lit run across a row near the bottom of the emulation area.
        $row = $h - 60
        $x0 = -1; $x1 = -1
        for ($i = 20; $i -lt $w - 20; $i++) { if (Lit $bmp.GetPixel($i, $row)) { if ($x0 -lt 0) { $x0 = $i }; $x1 = $i } }
        if ($x0 -lt 0) { throw "bottom screen not found" }
        $scale = ($x1 - $x0 + 1) / 320.0
        # Its top: just left of it is the top screen, which ends where the bottom screen starts.
        $cx = $x0 - 6; $y0 = -1
        for ($j = 80; $j -lt $h - 60; $j++) { if (Lit $bmp.GetPixel($cx, $j)) { $y0 = $j + 1 } }
        $bmp.Dispose()
        if ($y0 -lt 0) { throw "top of the bottom screen not found" }
        $sx = $r.L + $x0 + [int](($X + 0.5) * $scale); $sy = $r.T + $y0 + [int](($Y + 0.5) * $scale)
        # Qt only sees a press where it has seen the mouse arrive, so move onto the spot in two steps first.
        [W]::SetCursorPos($sx - 3, $sy - 3) | Out-Null
        Start-Sleep -Milliseconds 40
        [W]::mouse_event(0x0001, 3, 3, 0, [UIntPtr]::Zero)
        Start-Sleep -Milliseconds 60
        [W]::mouse_event(0x0002, 0, 0, 0, [UIntPtr]::Zero)
        Start-Sleep -Milliseconds 200
        [W]::mouse_event(0x0004, 0, 0, 0, [UIntPtr]::Zero)
        Write-Output "tapped ($X, $Y) at screen ($sx, $sy), scale $scale"
    }
    "hold" {
        $p = Get-Win
        [W]::SetForegroundWindow($p.MainWindowHandle) | Out-Null
        Start-Sleep -Milliseconds 200
        $vks = @()
        foreach ($k in $Keys.Split(",")) { $vks += [byte][System.Windows.Forms.Keys]::$k }
        foreach ($vk in $vks) {
            $sc = [byte][W]::MapVirtualKey($vk, 0)
            $fl = 0; if ($vk -ge 37 -and $vk -le 40) { $fl = 1 }   # arrow keys are extended
            [W]::keybd_event($vk, $sc, $fl, [UIntPtr]::Zero)
        }
        Start-Sleep -Milliseconds $Ms
        foreach ($vk in $vks) {
            $sc = [byte][W]::MapVirtualKey($vk, 0)
            $fl = 2; if ($vk -ge 37 -and $vk -le 40) { $fl = 3 }
            [W]::keybd_event($vk, $sc, $fl, [UIntPtr]::Zero)
        }
        Write-Output "held $Keys for $Ms ms"
    }
}
