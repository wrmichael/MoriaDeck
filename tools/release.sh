#!/bin/sh
# Build a MoriaDeck release (Linux / WSL / macOS, ESP-IDF 6.1 environment loaded). Windows: release.ps1.
#
#   docs/firmware/MoriaDeck.bin        the app image: put it in the firmware folder of MultiDeck's microSD card
#   docs/firmware/MoriaDeck.txt        its title and description for MultiDeck's tile
#   docs/firmware/moriadeck-full.bin   bootloader + partition table + MoriaDeck, for address 0x0 (no MultiDeck)
#   docs/firmware/otadata.bin          blank slot selector (0x7C0000)
#   docs/manifest.json                 for the browser installer (ESP Web Tools)
#   docs/assets/moria.pak, version.txt pictures and fonts the board downloads to its card
set -e
cd "$(dirname "$0")/.."
VER=$(head -n1 version.txt | tr -d '\r\n ')
echo "MoriaDeck $VER"
# the pictures are made with numpy + Pillow; the generated files are in git, so this step may be skipped
PY=${ASSET_PYTHON:-python3}
if $PY -c "import numpy, PIL" 2>/dev/null; then $PY tools/make_builtin.py && $PY tools/make_assets.py
else echo "numpy/Pillow not found for $PY: using the generated files already in git (set ASSET_PYTHON to remake them)"; fi
idf.py build
mkdir -p docs/firmware
cp build/moriadeck.bin docs/firmware/MoriaDeck.bin
printf 'MoriaDeck %s\nA Moria-style 3D dungeon crawler by AC9HP. Friends join from a web browser.\n' "$VER" > docs/firmware/MoriaDeck.txt
cd build
grep -v ota_data_initial flash_args > flash_args_merge
python -m esptool --chip esp32p4 merge-bin -o "moriadeck-$VER-full.bin" @flash_args_merge
cd ..
cp "build/moriadeck-$VER-full.bin" docs/firmware/moriadeck-full.bin
cp build/ota_data_initial.bin docs/firmware/otadata.bin
cat > docs/manifest.json <<JSON
{
  "name": "MoriaDeck",
  "version": "$VER",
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
JSON
ls -la docs/firmware
