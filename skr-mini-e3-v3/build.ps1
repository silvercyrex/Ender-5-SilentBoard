<#
  Builds the printer and screen firmware for the SKR Mini E3 V3.0, and puts everything for the cards and the Pi together.

  It works in a temporary folder, so the files of the normal (Creality 4.2.7) firmware do not change.
  The results go to skr-mini-e3-v3\output: Printer and Screen are the content of two SD cards, Pi is copied to the
  Raspberry Pi. README.txt in it says how. The first run downloads build tools and takes several minutes.

  Needs: git, and PlatformIO from VS Code.
#>
param(
  [ValidateSet('All', 'Printer', 'Screen', 'Pi')] [string] $What = 'All',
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

# An empty folder in output, so that nothing of an older version stays in it
function New-OutputFolder([string] $Name) {
  $dir = Join-Path $out $Name
  if (Test-Path $dir) { Remove-Item -Recurse -Force $dir }
  New-Item -ItemType Directory -Force $dir | Out-Null
  $dir
}

if ($What -ne 'Pi' -and -not (Test-Path $PlatformIO)) { throw "PlatformIO not found: $PlatformIO" }

if ($What -in 'All', 'Printer') {
  $dir = New-WorkFolder 'printer'
  foreach ($item in 'Marlin', 'buildroot', 'ini', 'platformio.ini') { Copy-Item -Recurse (Join-Path $repo $item) $dir }
  Invoke-Step 'Printer settings' { & $Python "$here\marlin\apply.py" $dir }
  Invoke-Step 'Printer firmware' { & $PlatformIO run -d $dir -e STM32G0B1RE_btt }
  # stops when Marlin has an option that has no place on the screen
  Invoke-Step 'Options and places' { & $Python "$here\tft\test\coverage.py" "$dir\.pio\build\STM32G0B1RE_btt\firmware.elf" --marlin $dir }
  Copy-Item "$dir\.pio\build\STM32G0B1RE_btt\firmware.bin" (New-OutputFolder 'Printer')
}

if ($What -in 'All', 'Screen') {
  $dir = New-WorkFolder 'screen'
  Invoke-Step 'Screen source' { git -c core.autocrlf=false clone --quiet $ScreenSource $dir }
  Invoke-Step 'Screen version' { git -C $dir -c core.autocrlf=false checkout --quiet 3c46b69 }
  foreach ($item in 'UI', 'WiFi') { Copy-Item -Recurse "$here\tft\$item" "$dir\TFT\src\User\$item" }
  Invoke-Step 'Screen changes' { git -C $dir apply --ignore-whitespace "$here\tft\hooks.patch" }
  Invoke-Step 'Screen firmware' { & $PlatformIO run -d $dir -e BIGTREE_TFT35_E3_V3_0 }
  $card = New-OutputFolder 'Screen'
  Copy-Item "$dir\.pio\build\BIGTREE_TFT35_E3_V3_0\BIGTREE*.bin" $card
  Copy-Item "$here\tft\config.ini" $card
  # Letters, icons and help texts. They belong to exactly this firmware
  New-Item -ItemType Directory "$card\TFT35" | Out-Null
  Copy-Item "$here\tft\assets\TFT35\ui.bin" "$card\TFT35"
}

if ($What -in 'All', 'Pi') {
  # As steps 3 and 8 of pi\README.md want it: shaper inside, without the tests
  $card = Join-Path (New-OutputFolder 'Pi') 'printer-pi'
  Copy-Item -Recurse "$here\pi" $card
  Copy-Item -Recurse "$here\shaper" "$card\shaper"
  Get-ChildItem -Recurse -Directory $card | Where-Object { $_.Name -in 'tests', '__pycache__' } | Remove-Item -Recurse -Force
}

Copy-Item "$here\docs\CARDS.txt" "$out\README.txt"
$licences = New-OutputFolder 'Licences'
Copy-Item (Join-Path $repo 'LICENSE') "$licences\GPL-3.0.txt"
Copy-Item "$here\tft\assets\fonts\OFL.txt" "$licences\Barlow-OFL.txt"
# Do firmware and ui.bin belong together, and does everything fit into the chips?
Invoke-Step 'Files for the cards' { & $Python "$here\tft\test\cards.py" $out }
Write-Host "Done. The files are in $out"
