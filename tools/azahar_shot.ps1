# Launch a .3dsx/.cia/.app in Azahar, wait, capture the Azahar window, optionally send keys, close.
# Usage: pwsh tools/azahar_shot.ps1 -Rom sts3ds.3dsx -Out docs/evidence/x.png [-Seconds 8] [-Keys "m"] [-OutAfter y.png] [-AfterMs 3000] [-Again z.png] [-AgainMs 700] [-Series N] [-SeriesMs 500] [-AfterSeries N] [-Keep]
#
# Capture uses PrintWindow, so it records Azahar even if another window is in front.
# Keys are sent ONLY after verifying Azahar is the foreground window; otherwise they are
# skipped (never typed into some other app). Azahar default map: START = M, A = A, B = S.
param(
    [Parameter(Mandatory)] [string] $Rom,
    [Parameter(Mandatory)] [string] $Out,
    [int] $Seconds = 8,
    [switch] $Keep,
    [switch] $NoKill,           # leave other Azahar windows running (use with -Azahar: a copy with its own user folder)
    [string] $Keys,
    [string] $OutAfter,
    [int] $AfterMs = 3000,
    [string] $Again,            # a second shot of the same run, AgainMs later (no keys): shows animation
    [int] $AgainMs = 700,
    [int] $Series = 0,          # Series more shots, SeriesMs apart, saved as <Out>_1.png ... (no keys)
    [int] $SeriesMs = 500,
    [int] $AfterSeries = 0,     # AfterSeries more shots after OutAfter, SeriesMs apart (the keys' effect over time)
    [string] $Azahar = "$env:LOCALAPPDATA\Programs\azahar\azahar-windows-msvc-2127.1.1\azahar.exe"
)
Add-Type -AssemblyName System.Drawing
Add-Type @"
using System; using System.Runtime.InteropServices;
public class AzWin {
  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out R r);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
  [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int cmd);
  [DllImport("user32.dll")] public static extern bool IsIconic(IntPtr h);
  [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr hdc, uint flags);
  [DllImport("user32.dll")] public static extern void keybd_event(byte vk, byte scan, uint flags, UIntPtr extra);
  [StructLayout(LayoutKind.Sequential)] public struct R { public int L, T, Ri, B; }
}
"@ -ErrorAction SilentlyContinue
[AzWin]::SetProcessDPIAware() | Out-Null

function Get-Shot($hwnd, $path) {
    $r = New-Object AzWin+R
    [AzWin]::GetWindowRect($hwnd, [ref]$r) | Out-Null
    $bmp = New-Object System.Drawing.Bitmap ($r.Ri - $r.L), ($r.B - $r.T)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $hdc = $g.GetHdc()
    $ok = [AzWin]::PrintWindow($hwnd, $hdc, 2)   # PW_RENDERFULLCONTENT
    $g.ReleaseHdc($hdc)
    New-Item -ItemType Directory -Force (Split-Path $path) | Out-Null
    $bmp.Save($path)
    return $ok
}

function Focus-Window($hwnd) {
    # Try a plain SetForegroundWindow first; fall back to minimise + restore. (No ALT trick:
    # ALT would open Azahar's menu bar and swallow the next keypress.)
    [AzWin]::SetForegroundWindow($hwnd) | Out-Null
    Start-Sleep -Milliseconds 300
    if ([AzWin]::GetForegroundWindow() -ne $hwnd) {
        [AzWin]::ShowWindow($hwnd, 6) | Out-Null       # SW_MINIMIZE
        Start-Sleep -Milliseconds 300
        [AzWin]::ShowWindow($hwnd, 9) | Out-Null       # SW_RESTORE
        [AzWin]::SetForegroundWindow($hwnd) | Out-Null
    }
    Start-Sleep -Milliseconds 500
    return ([AzWin]::GetForegroundWindow() -eq $hwnd)
}

if (-not $NoKill) { Get-Process azahar -ErrorAction SilentlyContinue | Stop-Process }
$romPath = (Resolve-Path $Rom).Path
$p = Start-Process $Azahar -ArgumentList "`"$romPath`"" -PassThru
Start-Sleep -Seconds $Seconds
$p.Refresh()
if ($p.HasExited) { Write-Error "Azahar exited early (code $($p.ExitCode))"; exit 1 }
$hwnd = $p.MainWindowHandle
if ([AzWin]::IsIconic($hwnd)) { [AzWin]::ShowWindow($hwnd, 9) | Out-Null; Start-Sleep -Seconds 2 }   # opened minimised: restore
$ok = Get-Shot $hwnd $Out
"title: $($p.MainWindowTitle)  saved: $Out  (PrintWindow ok: $ok)"
for ($i = 1; $i -le $Series; $i++) {
    Start-Sleep -Milliseconds $SeriesMs
    $sp = [IO.Path]::ChangeExtension($Out, $null).TrimEnd('.') + "_$i.png"
    $null = Get-Shot $hwnd $sp
}
if ($Series) { "series: $Series shots after $Out" }
if ($Again) { Start-Sleep -Milliseconds $AgainMs; $ok3 = Get-Shot $hwnd $Again; "second shot: $Again (ok: $ok3)" }

if ($Keys) {
    if (Focus-Window $hwnd) {
        # Hold each key ~200 ms: the emulated HID samples once per frame, so a SendKeys tap can be missed.
        foreach ($ch in $Keys.ToUpper().ToCharArray()) {
            $vk = [byte][char]$ch
            [AzWin]::keybd_event($vk, 0, 0, [UIntPtr]::Zero)
            Start-Sleep -Milliseconds 200
            [AzWin]::keybd_event($vk, 0, 2, [UIntPtr]::Zero)
            Start-Sleep -Milliseconds 200
        }
        Start-Sleep -Milliseconds $AfterMs
        $p.Refresh()
        "title after keys '$Keys': $($p.MainWindowTitle)"
        if ($OutAfter) { $ok2 = Get-Shot $hwnd $OutAfter; "after-keys shot: $OutAfter (ok: $ok2)" }
        if ($OutAfter -and $AfterSeries) {          # more shots after the keys, SeriesMs apart: <OutAfter>_1.png ...
            for ($i = 1; $i -le $AfterSeries; $i++) {
                Start-Sleep -Milliseconds $SeriesMs
                Get-Shot $hwnd ($OutAfter -replace '\.png$', "_$i.png") | Out-Null
            }
            "after-keys series: $AfterSeries shots"
        }
    } else {
        "keys NOT sent: could not bring Azahar to the foreground"
    }
}
if (-not $Keep) { Stop-Process -Id $p.Id -ErrorAction SilentlyContinue }
