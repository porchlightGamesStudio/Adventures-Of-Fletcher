# Launch the ROM in mGBA, wait, and save a picture of the mGBA window to preview\mgba_window.png.
# Usage: powershell -ExecutionPolicy Bypass -File tools\capture_mgba.ps1 [-Seconds 5]
param([int]$Seconds = 5, [int]$Shots = 1, [int]$Every = 3, [string]$Name = "mgba_window", [string]$Rom = "Adventures_Of_Fletcher.gba")
$root = Split-Path $PSScriptRoot -Parent
Add-Type -AssemblyName System.Drawing
Add-Type @"
using System; using System.Runtime.InteropServices;
public static class Win {
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr hdc, uint flags);
  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
}
"@
[void][Win]::SetProcessDPIAware()
$p = Start-Process "C:\Program Files\mGBA\mGBA.exe" -ArgumentList '-3', "$root\$Rom" -PassThru
Start-Sleep $Seconds
$p.Refresh()
$h = $p.MainWindowHandle
for($i = 1; $i -le $Shots; $i++) {
  $r = New-Object Win+RECT
  [void][Win]::GetWindowRect($h, [ref]$r)
  $bmp = New-Object System.Drawing.Bitmap ($r.R - $r.L), ($r.B - $r.T)
  $g = [System.Drawing.Graphics]::FromImage($bmp)
  $hdc = $g.GetHdc()
  [void][Win]::PrintWindow($h, $hdc, 2)   # PW_RENDERFULLCONTENT
  $g.ReleaseHdc($hdc)
  $file = if($Shots -eq 1) { "$root\preview\$Name.png" } else { "$root\preview\$Name-$i.png" }
  $bmp.Save($file)
  "saved $file"
  if($i -lt $Shots) { Start-Sleep $Every }
}
Stop-Process -Id $p.Id
