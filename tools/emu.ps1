param(
    [string]$Action,          # launch | shot | hold | stop
    [string]$Rom = "",
    [string]$Out = "",
    [string]$Keys = "",       # for hold: comma list of virtual-key names, e.g. "Up" or "Left,Q"
    [int]$Ms = 500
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
  public struct RECT { public int L, T, R, B; }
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
