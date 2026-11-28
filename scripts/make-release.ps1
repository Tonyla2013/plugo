# ESP OS — zkopíruje sestavený firmware do host/public pro Web Serial instalaci.
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$firmware = Join-Path $root "firmware"
$build = Join-Path $firmware ".pio\build\esp32s3"
$dest = Join-Path $root "host\public\firmware"
$pio = "$env:USERPROFILE\.platformio\penv\Scripts\pio.exe"

if (-not (Test-Path $pio)) {
  Write-Error "PlatformIO nenalezeno: $pio"
}

Push-Location $firmware
& $pio run
if ($LASTEXITCODE -ne 0) { Pop-Location; exit $LASTEXITCODE }
Pop-Location

New-Item -ItemType Directory -Force -Path $dest | Out-Null
$files = @("bootloader.bin", "partitions.bin", "firmware.bin")
foreach ($name in $files) {
  $src = Join-Path $build $name
  if (-not (Test-Path $src)) { Write-Error "Chybí $src — nejdřív sestav firmware." }
  Copy-Item -Force $src (Join-Path $dest $name)
}

$version = "1.0.0"
$appH = Join-Path $firmware "src\app.h"
if (Test-Path $appH) {
  $txt = Get-Content -Raw $appH
  if ($txt -match '#define ESP_OS_VERSION "([^"]+)"') { $version = $Matches[1] }
}

$manifest = @{
  name = "ESP OS"
  version = $version
  new_install_prompt_erase = $true
  builds = @(
    @{
      chipFamily = "ESP32-S3"
      parts = @(
        @{ path = "bootloader.bin"; offset = "0x0" },
        @{ path = "partitions.bin"; offset = "0x8000" },
        @{ path = "firmware.bin"; offset = "0x10000" }
      )
    }
  )
}
$manifest | ConvertTo-Json -Depth 6 | Set-Content -Encoding utf8 (Join-Path $dest "manifest.json")
Write-Host "Release $version -> $dest"