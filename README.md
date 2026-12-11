# MoriaDeck

**A Moria-style 3D dungeon crawler for the RigDeck board, by AC9HP.** Walk down from the town of Moria
through fifty levels of mines to the Balrog, in first person on the 7-inch touch screen. Friends join the
same game from a phone or computer browser over Wi-Fi, each with their own character and their own 3D view.

![Start-up](docs/img/splash.png)

| | |
|---|---|
| ![Town](docs/img/town.png) | ![Dungeon](docs/img/dungeon.png) |
| ![Dragon](docs/img/dragon.png) | ![A new adventurer](docs/img/create.png) |

MoriaDeck runs on the **Waveshare ESP32-P4-WIFI6-Touch-LCD-7B** (1024 x 600), the board
[RigDeck](https://github.com/wrmichael/RigDeck) runs on, and it is built to be started from
[MultiDeck](https://github.com/wrmichael/MultiDeck).

## The game

After *Moria* (Robert Alan Koeneke, 1983), the rogue-like that was text on the PC and tiles on the Amiga:

- **The town**: six shops (General Store, Armoury, Weaponsmith, Temple, Alchemy shop, Magic shop) and the
  stairs down. Buy and sell; shops buy only their own kind of goods.
- **The mines**: levels 1 to 50 (50 ft each), made new each time you arrive, as in Moria. Rooms (lit ones get
  rarer deeper down), corridors, doors, rubble, magma and quartz veins (some with treasure: dig them), traps.
- **8 races and 6 classes**: Human, Half-Elf, Elf, Halfling, Gnome, Dwarf, Half-Orc, Half-Troll; Warrior,
  Mage, Priest, Rogue, Ranger, Paladin. 27 mage spells and priest prayers, learnt by level.
- **About 65 monsters** from Moria's list, from Grey molds and Fang, Farmer Maggot's Dog, through orcs,
  trolls, wights and young dragons, to Ancient multi-hued dragons and **the Balrog of Moria** at 2500 ft.
  Kill it to win.
- Weapons, armour, torches and lanterns (light runs out), food (you get hungry), potions, scrolls (Word of
  Recall, Magic Mapping, Enchant ...), wands and rings. Monsters carry gold and things.
- **Turn-based** when you play alone: nothing moves until you do. When web players are in the party, a turn
  waits for everyone, but never more than 0.6 s.
- Taking the stairs or reading Word of Recall moves **the whole party**. Death is permanent (the tombstone).

**Touch controls:** the arrows (hold to repeat), or tap the view: left / right edge turns, upper middle
steps forward, lower middle steps back. Walk into a monster to fight it, into a door to open it, into a
shop's door to go in. *Cast* (spells), *Bag* (use, wear, drop), *Quaff*, *Read*, *Dig* (veins, rubble),
*Rest*, *Search* (traps), *Map*, *Menu* (save, settings, back to MultiDeck). Tap the small map for the
big one.

## Playing from a browser

The board serves a web page on port 80, on its hotspot **MoriaDeck-XXXXXX** (http://192.168.4.1, password
`moriadeck`, or RigDeck's hotspot password when RigDeck is set up) and on your home network (the address is
on the title screen and in the menu). Start a game on the touch screen; then up to three more players open
the page, pick a name, race and class, and appear next to the party. They see the dungeon in 3D in the
browser (keys: arrows or W A S D, Q / E turn, R rest, T dig, F search, I bag, C cast, M map, > stairs).

![The web page](docs/img/web.png)

The page's **Tools** also:

- **download a character** (yours, or the touch screen player's) as a `.moria.json` file, and **bring one in**
  on another board: carry a hero from one MoriaDeck game to another;
- **download and upload the saved game** (single player only: while nobody plays from a browser);
- set the board's **Wi-Fi network**;
- **files on the card**: see them, **delete** any of them (a damaged `moria.pak`, an old save), **upload `moria.pak`**
  from the computer (in checked 32 kB pieces), or have the board **download the pictures again now**;
- **download the log** (`/log.txt`, see below).

## Installing

**With MultiDeck (recommended):** copy `MoriaDeck.bin` and `MoriaDeck.txt` (from
[docs/firmware](docs/firmware) or the release) into the `firmware` folder of the microSD card, or drop the
`.bin` on MultiDeck's web page. Tap the MoriaDeck tile. Power off and on returns to MultiDeck, and so does
*Menu > Back to MultiDeck*.

**On its own:** https://wrmichael.github.io/MoriaDeck/ in Chrome or Edge, *Install MoriaDeck* (this
replaces MultiDeck in the factory partition; MultiDeck's flasher page puts it back). Or:
`python -m esptool --chip esp32p4 write-flash 0x0 moriadeck-full.bin 0x7C0000 otadata.bin`.

**The microSD card** (FAT32) holds the game's folder `moriadeck/`:

| file | |
|---|---|
| `moria.pak` | pictures, fonts and title (3 MB). **Downloaded the first time** from https://wrmichael.github.io/MoriaDeck/assets/ over Wi-Fi; you can also copy [docs/assets/moria.pak](docs/assets/moria.pak) there yourself. |
| `save.dat` | the saved game (saved on every level change, every 200 turns and from the menu) |
| `log.txt` | **every error and warning** from the firmware, with the reason for each restart (crash, watchdog, brown-out); `log.old.txt` after 512 kB |

**Wi-Fi at start:** MoriaDeck joins the home network set on its own screen or web page, or else MultiDeck's,
or else RigDeck's. When none is set, or joining fails, it asks: pick a network and type the password on the
screen, or *Skip* (or *Don't ask again*). Without the asset pack the game still plays, in plain colours.

**Sound:** Fur Elise (Beethoven, public domain) plays on the start-up screen; hits, gold, doors and stairs
make sounds. Settings: brightness, sound, asking for Wi-Fi.

## Building

ESP-IDF 6.1 (as RigDeck and MultiDeck). Every component is in `components/` (no component manager):

```
cd C:\src
git clone https://github.com/wrmichael/MoriaDeck.git
cd MoriaDeck
start.bat                       (ESP-IDF 6.1 PowerShell here, component manager off)
idf.py build
idf.py -p COM5 flash            (on its own; or put build\moriadeck.bin on MultiDeck's card)
.\release.ps1                   (release files in docs\)
```

Or double-click, as for RigDeck and MultiDeck: `tools\update_flash.bat` (pull, build, flash on its own) and
`tools\release.bat` (pull, build the release files). Both discard local changes (`git checkout -- .`).

On Linux: `source tools/env.sh` (edit the paths), `idf.py build`, `sh tools/release.sh`.

**On a PC, without the board:** `sh host/build.sh` builds the same game, screen and web API for Linux;
`build/host/moriadeck build/card "<script>" serve 8080` plays a script (taps, waits, screenshots) and then
serves the web page at http://127.0.0.1:8080 (see host/host.c). The screenshots here come from it.

## Files

| | |
|---|---|
| `game/` | the game, plain C shared by the board and the PC: rules (`game.c`), levels (`gen.c`), data (`data.c`), 3D view (`r3d.c`), touch screen (`ui.c`), drawing and asset pack (`gfx.c`), web API (`webapi.c`) |
| `main/` | the board: display and touch (`board.c`), sound (`audio.c`), Wi-Fi (`net.c`), web server and download (`web.c`), card log (`sdlog.c`), start-up and settings (`app_main.c`) |
| `web/index.html` | the browser players' page (built into the firmware) |
| `tools/` | `make_assets.py` (draws every texture, monster and item; writes `docs/assets/moria.pak`), `make_builtin.py` (fonts and gold logos in the firmware) |
| `components/` | EK79007 panel, GT911 touch, ES8311 codec (esp_codec_dev), esp_hosted (RigDeck's patched copy), multideck_return |
| `host/` | the PC build |
| `docs/` | GitHub Pages: installer, firmware, asset pack |

## Hardware notes

Same board set-up as Waveshare's board support package: MIPI-DSI 2 lanes, EK79007 1024 x 600 at 60 Hz,
backlight GPIO 32 (active low), GT911 touch on I2C 7/8, ES8311 on I2S0 with the amplifier on GPIO 53,
microSD on SDMMC slot 0 (LDO 4), Wi-Fi through the ESP32-C6 on SDMMC slot 1. MoriaDeck draws straight into
the panel's two frame buffers (no LVGL). Flash layout: RigDeck's (`partitions.csv`).

## Licence

MIT (LICENSE). Moria is by Robert Alan Koeneke and others; MoriaDeck is a new game in its spirit, with its
own code and pictures (all drawn by `tools/make_assets.py`). Fonts: Audiowide (SIL OFL 1.1), DejaVu Sans
(Bitstream Vera licence). See THIRD_PARTY.md.
