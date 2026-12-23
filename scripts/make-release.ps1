# ESP OS — sestaví firmware pro všechny podporované čipy a zkopíruje ho do host/public
# pro Web Serial instalaci. Jeden manifest obsahuje všechny čipy; instalátor v prohlížeči
# si sám vybere ten, který je připojený.
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$firmware = Join-Path $root "firmware"
$dest = Join-Path $root "host\public\firmware"
$pio = "$env:USERPROFILE\.platformio\penv\Scripts\pio.exe"

if (-not (Test-Path $pio)) {
  Write-Error "PlatformIO nenalezeno: $pio"
}

# prostředí PlatformIO, rodina čipu pro ESP Web Tools, kde začíná zavaděč
$boards = @(
  @{ env = "esp32s3"; chip = "ESP32-S3"; boot = "0x0" },
  @{ env = "esp32";   chip = "ESP32";    boot = "0x1000" },
  @{ env = "esp32s2"; chip = "ESP32-S2"; boot = "0x1000" },
  @{ env = "esp32c3"; chip = "ESP32-C3"; boot = "0x0" }
)

Push-Location $firmware
foreach ($b in $boards) {
  & $pio run -e $b.env
  if ($LASTEXITCODE -ne 0) { Pop-Location; exit $LASTEXITCODE }
}
Pop-Location

$builds = @()
foreach ($b in $boards) {
  $build = Join-Path $firmware (".pio\build\" + $b.env)
  $out = Join-Path $dest $b.env
  New-Item -ItemType Directory -Force -Path $out | Out-Null
  foreach ($name in @("bootloader.bin", "partitions.bin", "firmware.bin")) {
    $src = Join-Path $build $name
    if (-not (Test-Path $src)) { Write-Error "Chybí $src — sestavení $($b.env) selhalo." }
    Copy-Item -Force $src (Join-Path $out $name)
  }
  $builds += @{
    chipFamily = $b.chip
    parts = @(
      @{ path = "$($b.env)/bootloader.bin"; offset = $b.boot },
      @{ path = "$($b.env)/partitions.bin"; offset = "0x8000" },
      @{ path = "$($b.env)/firmware.bin"; offset = "0x10000" }
    )
  }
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
  builds = $builds
}
$manifest | ConvertTo-Json -Depth 6 | Set-Content -Encoding utf8 (Join-Path $dest "manifest.json")
Write-Host "Release $version ($($boards.Count) čipy) -> $dest"
