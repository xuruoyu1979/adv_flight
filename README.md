# adv_kys — kys-cpp (金庸群侠传复刻) port for Cardputer ADV

Work-in-progress ESP-IDF firmware that compiles the `kys-cpp` game sources for
M5Stack Cardputer ADV (ESP32-S3FN8, 8 MB flash, **no PSRAM**, ~330 KB RAM,
ST7789 240x135, TCA8418 keyboard).

## What works

- `main/compat/`: a small software **SDL3 compatibility layer** implemented
  directly on the framebuffer (`sdl3_*.cpp`): textures are
  down-scaled RGB565(+alpha) buffers, drawing goes through a simple
  scanline/triangle rasterizer into a 240x135 backbuffer that is pushed to
  the panel. SDL3_ttf is served from a compact pre-built bitmap font
  (`tools/gen_bitmap_font.py`, magic `KYSBMF1`), SDL3_image from stb_image
  (plus a raw `KYSIMG1` format), SDL3_mixer / SDL audio are no-op stubs.
  Keyboard events are generated from the TCA8418 matrix.
- `main/platform.c`: display, keyboard, SD card over SDSPI with VFS+FATFS
  mounted at `/sdcard` (game data expected under `/sdcard/kys/game/`).
- `kys_src/`: patched copy of the kys-cpp sources (`src/`, `mlcc/`, `cifa/`,
  `others/`):
  - SQLite + glaze removed: `KYSADV01` binary save format (`Save.cpp`) using
    the `glz::meta` tables via a tiny glaze-compatible stub
    (`main/compat/glaze/glaze.hpp`).
  - MCP server, networking (`BattleNetwork`), `RunNodeFromJson` removed.
  - `Event::x50` reduced from 0x10000 to 0x800 ints (256 KB -> 8 KB);
    `Hanz2Piny` pinyin table (84 KB) stubbed.
  - `Engine::delay/getTicks` use `esp_timer` instead of `<chrono>`.
- Boots on the real device: engine init completes, `TitleScene` loop runs
  (frame present to panel) with the game-data directory on SD.

## Known blockers

1. **Game resources**: kys-cpp expects the author's shared "4in1" resource
   pack (Baidu pan, not in the repo). The DOS original archive (`DOS原版.rar`)
   has the 16-bit data; `tools/xia`, `tools/trans50`, `tools/abc` (host builds)
   can convert it, but picture numbering (smap/sdx/smp global ids) differs
   from what current kys-cpp screens expect (e.g. `title` ids 153/154, 126,
   3/4/6 exist only in the 4in1 pack). A converted `game/` dir must be placed
   at `/sdcard/kys/game/` (`config/kysmod.ini`, `resource/`, `font/chinese.ttf`
   (bitmap font), `cc/`, `save/0.db` (KYSADV01) + `allsin.grp`/`alldef.grp`,
   `script/event-cifa/`, `list/`).
2. **RAM**: the unmodified engine keeps the whole save in RAM
   (294 `Role` x 840 B = 247 KB; `SubMapInfo` 53 KB x 84 ≈ 4.5 MB; MainScene
   480x480 layers ≈ 16 MB). On this PSRAM-less chip the save/map data must be
   re-worked to load lazily from SD (compact structs + on-demand submap /
   tile fetching) before gameplay can work. Static DRAM use was reduced from
   >300 KB to 11 KB data + 102 KB bss (64.8 KB backbuffer), leaving ~227 KB
   heap.
3. Text readability: the UI is designed for 1280x720; on 240x135 logical
   font sizes 20-30 become 4-6 px. Needs a font/UI scale redesign.
4. Audio is stubbed (ES8311 driver from adv_worldfight can be re-used).

## Build

```bash
. ~/esp/esp-idf-v5.4.1/export.sh
python $IDF_PATH/tools/idf.py -B build -DIDF_TARGET=esp32s3 build
# image: build/adv_kys.bin (2.2 MB) -> fits the flippe (ota_0) 0x170000 slot
```
