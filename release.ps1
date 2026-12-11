# Build a MoriaDeck release on Windows, from the ESP-IDF 6.1 PowerShell, in the MoriaDeck folder:
#     .\release.ps1
# Bump version.txt first. Writes the same files as tools/release.sh (see there), then:
#     git add docs version.txt ; git commit -m "Release X.Y.Z" ; git push
$ErrorActionPreference = "Continue"
Set-Location -Path $PSScriptRoot
$ver = (Get-Content version.txt -TotalCount 1).Trim()
Write-Host "Building MoriaDeck $ver ..." -ForegroundColor Cyan
# The pictures are made with numpy + Pillow (pip install numpy pillow); the generated files are in git.
python -c "import numpy, PIL" 2>$null
if ($LASTEXITCODE -eq 0) { python tools\make_builtin.py; python tools\make_assets.py }
else { Write-Host "numpy/Pillow not installed: using the generated pictures already in git" -ForegroundColor Yellow }
$env:IDF_COMPONENT_MANAGER = "0"
idf.py build
if ($LASTEXITCODE -ne 0) { throw "Build failed" }
New-Item -ItemType Directory -Force -Path docs\firmware | Out-Null
Copy-Item -Force build\moriadeck.bin docs\firmware\MoriaDeck.bin
[System.IO.File]::WriteAllText((Join-Path $PSScriptRoot "docs\firmware\MoriaDeck.txt"), "MoriaDeck $ver`nA Moria-style 3D dungeon crawler by AC9HP. Friends join from a web browser.`n")
Push-Location build
try {
    $args = Get-Content flash_args | Where-Object { $_ -notmatch "ota_data_initial" }
    [System.IO.File]::WriteAllLines((Join-Path (Get-Location) "flash_args_merge"), $args)
    python -m esptool --chip esp32p4 merge-bin -o "moriadeck-$ver-full.bin" "@flash_args_merge"
    if ($LASTEXITCODE -ne 0) { throw "merge-bin failed" }
} finally { Pop-Location }
Copy-Item -Force "build\moriadeck-$ver-full.bin" docs\firmware\moriadeck-full.bin
Copy-Item -Force build\ota_data_initial.bin docs\firmware\otadata.bin
$manifest = @"
{
  "name": "MoriaDeck",
  "version": "$ver",
  "new_install_prompt_erase": false,
  "new_install_improv_wait_time": 0,
  "builds": [
    {
      "chipFamily": "ESP32-P4",
      "parts": [
        { "path": "firmware/moriadeck-full.bin", "offset": 0 },
        { "path": "firmware/otadata.bin", "offset": 8126464 }
      ]
    }
  ]
}
"@
[System.IO.File]::WriteAllText((Join-Path $PSScriptRoot "docs\manifest.json"), $manifest)
Write-Host "Done. For MultiDeck: copy docs\firmware\MoriaDeck.bin and MoriaDeck.txt to the card's firmware folder." -ForegroundColor Green
