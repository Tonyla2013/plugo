# Plugo — sestaví firmware pro všechny podporované čipy a zkopíruje ho pro instalaci z prohlížeče:
#   host/public/firmware   (místní server, ESP Web Tools)
#   Hosting/plugo/firmware (nomix.cz, install.html — firmware + nastavení přes USB)
# Jeden manifest obsahuje všechny čipy; instalátor si sám vybere ten, který je připojený.
# Sestavuje se s výchozím návrhem (ESP_OS_BAKE=default) — do veřejných binárek se nikdy
# nedostane vlastní Wi‑Fi heslo z firmware/baked.json ani host/project.json.
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$firmware = Join-Path $root "firmware"
$dests = @((Join-Path $root "host\public\firmware"), (Join-Path $root "Hosting\plugo\firmware"))
$pio = "$env:USERPROFILE\.platformio\penv\Scripts\pio.exe"
$bootApp = "$env:USERPROFILE\.platformio\packages\framework-arduinoespressif32\tools\partitions\boot_app0.bin"
$genPart = "$env:USERPROFILE\.platformio\packages\framework-arduinoespressif32\tools\gen_esp32part.py"

if (-not (Test-Path $pio)) {
  Write-Error "PlatformIO nenalezeno: $pio"
}

# prostředí PlatformIO, rodina čipu, kde začíná zavaděč
$boards = @(
# noota = rozdělení „víc místa“ (jeden program, bez OTA), fsKB = kolik pak má úložiště
# ble = prostředí varianty „S Bluetooth“ (ESP32-C3: firmware s Bluetooth se vejde jen do jednoho
#       velkého programu, partitions_4mb_ble.csv), bleFsKB = úložiště v té variantě
  @{ env = "esp32s3"; chip = "ESP32-S3"; boot = "0x0";    noota = "partitions_noota.csv";     fsKB = 4864 },
  @{ env = "esp32";   chip = "ESP32";    boot = "0x1000"; noota = "partitions_4mb_noota.csv"; fsKB = 2112 },
  @{ env = "esp32s2"; chip = "ESP32-S2"; boot = "0x1000"; noota = "partitions_4mb_noota.csv"; fsKB = 2112 },
  @{ env = "esp32c3"; chip = "ESP32-C3"; boot = "0x0";    noota = "partitions_4mb_noota.csv"; fsKB = 2112; ble = "esp32c3ble"; bleFsKB = 1472 }
)

# v3.5: firmware v češtině (firmware/<čip>) i angličtině (firmware/en/<čip>, PLUGO_LANG=en):
# jazyk stránky, portálu Wi‑Fi i hlášek se volí při sestavení — instalátor /en/ bere ten anglický.
foreach ($lang in @("cs", "en")) {
  $langDests = @($dests | ForEach-Object { if ($lang -eq "cs") { $_ } else { Join-Path $_ $lang } })
  $oldBake = $env:ESP_OS_BAKE
  $env:ESP_OS_BAKE = "default"
  $env:PLUGO_LANG = $lang
  Push-Location $firmware
  # varování kompilátoru jdou na stderr — ve Windows PowerShell 5.1 by je "Stop" bral jako chybu
  $ErrorActionPreference = "Continue"
  try {
    foreach ($b in $boards) {
      & $pio run -e $b.env
      if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
      if ($b.ble) {
        & $pio run -e $b.ble
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
      }
    }
  } finally {
    Pop-Location
    $env:ESP_OS_BAKE = $oldBake
    Remove-Item Env:PLUGO_LANG -ErrorAction SilentlyContinue
    $ErrorActionPreference = "Stop"
  }
  if (-not (Test-Path $bootApp)) { Write-Error "Chybí $bootApp" }

  $builds = @()
  foreach ($b in $boards) {
    $build = Join-Path $firmware (".pio\build\" + $b.env)
    foreach ($dest in $langDests) {
      $out = Join-Path $dest $b.env
      New-Item -ItemType Directory -Force -Path $out | Out-Null
      foreach ($name in @("bootloader.bin", "partitions.bin", "firmware.bin")) {
        $src = Join-Path $build $name
        if (-not (Test-Path $src)) { Write-Error "Chybí $src — sestavení $($b.env) selhalo." }
        Copy-Item -Force $src (Join-Path $out $name)
      }
      Copy-Item -Force $bootApp (Join-Path $out "boot_app0.bin")
      & py -3 $genPart -q (Join-Path $firmware $b.noota) (Join-Path $out "partitions_noota.bin")
      if ($LASTEXITCODE -ne 0) { Write-Error "Rozdělení $($b.noota) nejde vytvořit." }
      if ($b.ble) {
        $bleBuild = Join-Path $firmware (".pio\build\" + $b.ble)
        Copy-Item -Force (Join-Path $bleBuild "firmware.bin") (Join-Path $out "firmware_ble.bin")
        Copy-Item -Force (Join-Path $bleBuild "partitions.bin") (Join-Path $out "partitions_ble.bin")
      }
    }
    $builds += [ordered]@{
      chipFamily = $b.chip
      parts = @(
        [ordered]@{ path = "$($b.env)/bootloader.bin"; offset = [Convert]::ToInt32($b.boot, 16) },
        [ordered]@{ path = "$($b.env)/partitions.bin"; offset = 0x8000 },
        [ordered]@{ path = "$($b.env)/boot_app0.bin"; offset = 0xe000 },
        [ordered]@{ path = "$($b.env)/firmware.bin"; offset = 0x10000 }
      )
      # instalátor na nomix.cz: při volbě „víc místa“ nahraje místo partitions.bin tohle
      noOta = [ordered]@{ path = "$($b.env)/partitions_noota.bin"; offset = 0x8000; fsKB = $b.fsKB }
    }
    # instalátor na nomix.cz: při volbě „S Bluetooth“ nahraje tenhle firmware a rozdělení
    if ($b.ble) {
      $builds[-1].ble = [ordered]@{
        firmware = [ordered]@{ path = "$($b.env)/firmware_ble.bin"; offset = 0x10000 }
        partitions = [ordered]@{ path = "$($b.env)/partitions_ble.bin"; offset = 0x8000 }
        fsKB = $b.bleFsKB
      }
    }
  }

  $version = "1.0.0"
  $appH = Join-Path $firmware "src\app.h"
  if (Test-Path $appH) {
    $txt = Get-Content -Raw $appH
    if ($txt -match '#define ESP_OS_VERSION "([^"]+)"') { $version = $Matches[1] }
  }

  $manifest = [ordered]@{
    name = "Plugo"
    version = $version
    new_install_prompt_erase = $true
    builds = $builds
  }
  $json = $manifest | ConvertTo-Json -Depth 6
  foreach ($dest in $langDests) {
    [IO.File]::WriteAllText((Join-Path $dest "manifest.json"), $json, (New-Object System.Text.UTF8Encoding($false)))
  }
  Write-Host "Release $version ($lang)"
}
Write-Host "Release $version ($($boards.Count) čipy, cs + en) -> $($dests -join ', ')"
