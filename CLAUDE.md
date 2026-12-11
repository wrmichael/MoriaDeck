# MoriaDeck — notes for Claude Code

A Moria-style 3D dungeon crawler for the Waveshare ESP32-P4-WIFI6-Touch-LCD-7B (1024x600), the RigDeck board.
Runs from MultiDeck (github.com/wrmichael/MultiDeck) or on its own. README.md is the user-facing description.

## Environment (Windows PC, C:\src\MoriaDeck)

- ESP-IDF 6.1 in `C:\Espressif`. Start from `start.bat` (ESP-IDF PowerShell, `IDF_COMPONENT_MANAGER=0`).
- **The component manager stays off.** Every component is vendored in `components/` (EK79007, GT911,
  esp_lcd_touch, esp_codec_dev, esp_hosted = RigDeck's patched copy, multideck_return).
- Build: `powershell -ExecutionPolicy Bypass -File tools\sync_config.ps1` then `idf.py build` (sync_config deletes
  `sdkconfig` when `sdkconfig.defaults` is newer). Double-click: `tools\update_flash.bat` (pull, build, flash on its own),
  `tools\release.bat` (pull, release files). **Both run `git checkout -- .` and `git pull`: commit first.**
- Flash on its own: `idf.py -p COMx flash` (replaces MultiDeck in factory). With MultiDeck: put
  `build\moriadeck.bin` in the card's `firmware` folder. **Ask the user before flashing.**
- Release: bump `version.txt`, `.\release.ps1` (or `tools\release.bat`), commit `docs` + `version.txt`.
- Serial log: as MultiDeck (`tools\capture.bat` there). The card's `moriadeck/log.txt` has every E/W line too.

## Testing without the board

- `sh host/build.sh` (Linux/WSL, gcc): the same `game/` code with a PC platform (host/host.c).
  `build/host/moriadeck build/card "wait 300; tap 500 300; ...; shot name"` writes PPM screenshots to
  `build/card/shots/`. Script commands are listed at the top of host/host.c (tap, hold, wait, shot, act,
  depth, mon, light, god, fuzz, bench, log). Add `serve 8090` to serve the web page against the real API.
- `fuzz N` plays N random turns; build with `-fsanitize=address,undefined` to check memory (see host/build.sh).
- The web page: Playwright against `serve`.

## Hard-won rules (from RigDeck / MultiDeck) — keep them

- **Card I/O uses POSIX open/read/write/lseek/fsync only. Never stdio FILE on the SD card** (picolibc bug,
  see MultiDeck's CLAUDE.md). Saves, the log, the asset pack and downloads all follow this.
- **Never erase NVS** (shared with RigDeck and MultiDeck). MoriaDeck's keys are in namespace `moriadeck`.
- `partitions.csv` is RigDeck's layout; do not change it.
- SD card (SDMMC slot 0) and the Wi-Fi chip (slot 1) share the SDMMC controller.
- The asset pack's version (`ASSET_VERSION` in game/ui.c, `VERSION` in tools/make_assets.py) must match, or
  the board downloads again. Bump both when the pack changes; the board downloads from
  https://wrmichael.github.io/MoriaDeck/assets/ (moria.pak + version.txt with size and CRC-32).
- `game/sprites.h` enum order = sprite and texture order in the pack (make_assets.py reads the header).
- `World` is saved as raw bytes: changing `world.h` structs makes old saves unloadable (they are refused,
  not misread: size check). Fine before 1.x players have saves worth keeping; after that, add a converter.

## Layout

| | |
|---|---|
| `game/world.h` | all state; `data.c` tables; `gen.c` levels + RNG; `game.c` rules and the turn clock |
| `game/r3d.c` | ray caster (walls, floor/ceiling, light, billboards) into RGB565 |
| `game/ui.c` | touch screen, immediate mode: `ui_step()` (input, game_update) then `ui_draw()` |
| `game/webapi.c` | JSON API for browser players; character files; save up/download |
| `main/` | board platform (plat.h implementation): display, touch, audio, Wi-Fi, httpd, download, SD log |
| `web/index.html` | browser client (own ray caster, reads the same moria.pak) |

## Style

Plain words on screen and in logs; the user reads both on the board. Branding: gold Audiowide, "by AC9HP".
