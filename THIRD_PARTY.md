# Third-party parts

| Part | Where | Licence |
|---|---|---|
| Audiowide font (Astigmatic) | `tools/Audiowide-Regular.ttf`, rendered into `game/builtin_assets.c` and `docs/assets/moria.pak` | SIL Open Font License 1.1 (`tools/OFL.txt`) |
| DejaVu Sans fonts | rendered into `game/builtin_assets.c` | Bitstream Vera / DejaVu licence (free use, modification and redistribution) |
| esp_lcd_ek79007 (Espressif, esp-iot-solution) | `components/esp_lcd_ek79007` | Apache-2.0 |
| esp_lcd_touch, esp_lcd_touch_gt911 (Espressif, esp-bsp) | `components/esp_lcd_touch*` | Apache-2.0 |
| esp_codec_dev (Espressif, esp-adf) | `components/esp_codec_dev` | Espressif modified MIT (see its LICENSE) |
| esp_hosted 3.1.0 (Espressif), RigDeck's patched copy | `components/espressif__esp_hosted` | Apache-2.0 (see its LICENSES) |
| multideck_return (MultiDeck) | `components/multideck_return` | MIT |
| ESP-IDF 6.1 | build system and drivers | Apache-2.0 |

Board settings (pins, panel timings, codec set-up) follow Waveshare's ESP32-P4-WIFI6-Touch-LCD-7B board support.
*Fur Elise* (Beethoven, 1810) is in the public domain; the arrangement in `main/audio.c` is MoriaDeck's.
Names of races, classes, monsters and items follow *Moria* (Robert Alan Koeneke and others) and Tolkien; all
code and pictures here are MoriaDeck's own.
