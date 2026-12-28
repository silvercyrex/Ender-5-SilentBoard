<#
  Builds the printer and screen firmware for the SKR Mini E3 V3.0.

  It works in a temporary folder, so the files of the normal (Creality 4.2.7) firmware do not change.
  The results go to skr-mini-e3-v3\output. The first run downloads build tools and takes several minutes.

  Needs: git, and PlatformIO from VS Code.
#>
param(
  [ValidateSet('All', 'Printer', 'Screen')] [string] $What = 'All',
  [string] $PlatformIO = "$env:USERPROFILE\.platformio\penv\Scripts\platformio.exe",
  [string] $Python = "$env:USERPROFILE\.platformio\penv\Scripts\python.exe",
  [string] $ScreenSource = 'https://github.com/bigtreetech/BIGTREETECH-TouchScreenFirmware.git',
  [string] $Work = "$env:SystemDrive\ender5-build"
)
$ErrorActionPreference = 'Stop'
$here = $PSScriptRoot
$repo = Split-Path $here
$out = Join-Path $here 'output'

function Invoke-Step([string] $Title, [scriptblock] $Command) {
  Write-Host "== $Title"
  $ErrorActionPreference = 'Continue'  # Windows PowerShell takes plain messages of git and PlatformIO for errors
  & $Command
  if ($LASTEXITCODE -ne 0) { throw "$Title failed (code $LASTEXITCODE)" }
}

function New-WorkFolder([string] $Name) {
  $dir = Join-Path $Work $Name
  if (Test-Path $dir) { Remove-Item -Recurse -Force $dir }
  New-Item -ItemType Directory -Force $dir | Out-Null
  $dir
}

if (-not (Test-Path $PlatformIO)) { throw "PlatformIO not found: $PlatformIO" }

if ($What -ne 'Screen') {
  $dir = New-WorkFolder 'printer'
  foreach ($item in 'Marlin', 'buildroot', 'ini', 'platformio.ini') { Copy-Item -Recurse (Join-Path $repo $item) $dir }
  Invoke-Step 'Printer settings' { & $Python "$here\marlin\apply.py" $dir }
  Invoke-Step 'Printer firmware' { & $PlatformIO run -d $dir -e STM32G0B1RE_btt }
  New-Item -ItemType Directory -Force "$out\Printer" | Out-Null
  Copy-Item "$dir\.pio\build\STM32G0B1RE_btt\firmware.bin" "$out\Printer\firmware.bin"
}

if ($What -ne 'Printer') {
  $dir = New-WorkFolder 'screen'
  Invoke-Step 'Screen source' { git -c core.autocrlf=false clone --quiet $ScreenSource $dir }
  Invoke-Step 'Screen version' { git -C $dir -c core.autocrlf=false checkout --quiet 3c46b69 }
  Copy-Item -Recurse "$here\tft\WiFi" "$dir\TFT\src\User\WiFi"
  Invoke-Step 'Screen changes' { git -C $dir apply --ignore-whitespace "$here\tft\hooks.patch" }
  Invoke-Step 'Screen firmware' { & $PlatformIO run -d $dir -e BIGTREE_TFT35_E3_V3_0 }
  New-Item -ItemType Directory -Force "$out\Screen" | Out-Null
  Copy-Item "$dir\.pio\build\BIGTREE_TFT35_E3_V3_0\BIGTREE*.bin" "$out\Screen"
  Copy-Item "$here\tft\config.ini" "$out\Screen"
  # Icons and fonts. A screen with older ones stops with "Found outdated data"
  Copy-Item -Recurse -Force "$dir\Copy to SD Card root directory to update\THEME_Unified Menu Material theme\TFT35" "$out\Screen"
}

Write-Host "Done. The files are in $out"
