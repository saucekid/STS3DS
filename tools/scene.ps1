# One command to see a scene: build (or reuse) the ROM for a set of dev flags, run it in Azahar, capture a
# series, and tile it into a contact sheet.
#
# Usage:
#   pwsh tools/scene.ps1 shopdemo=1                       # build if needed, 8 s wait, 6 shots 500 ms apart
#   pwsh tools/scene.ps1 "walk=1 stubroom=4" -Seconds 14 -Series 10 -SeriesMs 300
#   pwsh tools/scene.ps1 ftuedemo=4 -Keys a -AfterSeries 4   # press A after the first shot, then 4 more shots
#   pwsh tools/scene.ps1 shopdemo=1 -NoRun                 # just make sure the variant is built
#
# Each flag set's ROM is kept in build/variants/<flags>.3dsx and reused while no file under src/, romfs/ or the
# Makefile is newer, so switching back to a scene you already built skips the build entirely. Captures and the
# sheet go to build/shots/<flags>/ (sheet.png). The last line printed is the sheet's path.
param(
    [string] $Flags = "",
    [int] $Seconds = 8,
    [int] $Series = 6,
    [int] $SeriesMs = 500,
    [string] $Keys,
    [int] $AfterSeries = 0,
    [int] $Cols = 4,
    [switch] $Rebuild,
    [switch] $NoRun,
    [switch] $Keep
)
$ErrorActionPreference = "Stop"
$root = Split-Path $PSScriptRoot
Set-Location $root
$name = ($Flags.Trim() -replace '\s+', '_' -replace '[^A-Za-z0-9_=-]', '')
if (-not $name) { $name = "default" }
$variants = Join-Path $root "build/variants"; New-Item -ItemType Directory -Force $variants | Out-Null
$rom = Join-Path $variants "$name.3dsx"

# Fresh if the cached ROM is newer than every source the build reads
$newest = Get-ChildItem -Recurse -File src, romfs -ErrorAction SilentlyContinue | Sort-Object LastWriteTime -Descending | Select-Object -First 1
$mk = (Get-Item Makefile).LastWriteTime
$srcTime = if ($newest -and $newest.LastWriteTime -gt $mk) { $newest.LastWriteTime } else { $mk }
$fresh = (Test-Path $rom) -and ((Get-Item $rom).LastWriteTime -gt $srcTime) -and -not $Rebuild
if ($fresh) {
    "rom: cached $rom"
} else {
    $sw = [Diagnostics.Stopwatch]::StartNew()
    $bash = "C:\devkitPro\msys2\usr\bin\bash.exe"
    $out = & $bash -lc "cd /c/Projects/3ds/STS && make $Flags 2>&1"
    $errs = $out | Select-String -Pattern 'error' -CaseSensitive:$false
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path sts3ds.3dsx)) { $out | Select-Object -Last 30; throw "build failed" }
    if ($errs) { $errs | Select-Object -First 10 }
    Copy-Item sts3ds.3dsx $rom -Force
    "rom: built $rom in $([int]$sw.Elapsed.TotalSeconds) s"
}
if ($NoRun) { return }

$dir = Join-Path $root "build/shots/$name"
if (Test-Path $dir) { Remove-Item -Recurse -Force $dir }
New-Item -ItemType Directory -Force $dir | Out-Null
$shot = Join-Path $dir "shot.png"
$shotArgs = @{ Rom = $rom; Out = $shot; Seconds = $Seconds; Series = $Series; SeriesMs = $SeriesMs }
if ($Keys) { $shotArgs.Keys = $Keys; $shotArgs.OutAfter = (Join-Path $dir "after.png"); $shotArgs.AfterSeries = $AfterSeries; $shotArgs.AfterMs = $SeriesMs }
if ($Keep) { $shotArgs.Keep = $true }
& (Join-Path $PSScriptRoot "azahar_shot.ps1") @shotArgs

$shots = @($shot) + (1..$Series | ForEach-Object { Join-Path $dir "shot_$_.png" })
if ($Keys) { $shots += @(Join-Path $dir "after.png") + (1..$AfterSeries | ForEach-Object { Join-Path $dir "after_$_.png" }) }
$shots = $shots | Where-Object { Test-Path $_ }
$sheet = Join-Path $dir "sheet.png"
python (Join-Path $PSScriptRoot "contact_sheet.py") $sheet @shots --cols $Cols --labels
$sheet
