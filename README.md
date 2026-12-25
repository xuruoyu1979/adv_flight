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
  (plus a raw `KYSIMG1` format). SDL3_mixer/SDL audio are backed by the
  Cardputer ADV ES8311 codec + I2S (22050 Hz mono mixer task; WAVs streamed
  from SD).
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

## 4in1 resources (on SD at /sdcard/kys/game/)

`tools/prepare_game.py <4in1 game dir> <dst>` converts the author's 4-in-1 pack:
- PNGs -> `KYSIMG2` (logical size + pre-scaled RGB565 (+alpha) planes at 0.1875x,
  header 18 bytes); zip texture groups extracted to directories, `png_from_path=1`.
- `font/chinese.ttf` -> `KYSBMF1` bitmap font (glyphs of all game text).
- `save/0.zip` -> `save/0.db` (`KYSADV01` binary) + `allsin.grp`/`alldef.grp`.
- `config/kysmod.ini`: `png_from_path=1`, `zip_save=0`, `battle_mode=1`.

Status: the real title screen (title/154 art + 3 menu buttons) renders on the
device; SD mount has a power-cycle retry.

## Known blockers

1. **Save data RAM**: pressing Enter ("新的故事") runs `Save::load(0)`: 320 Roles
   (536 B each after int16 shrinking) + 200 Items + 93 Magics = ~230 KB, plus a
   53 KB submap data cache, on top of the 64.8 KB main texture + 16.3 KB scene
   texture + title textures. Heap is ~295 KB after SD mount; `readRecords<Role>`
   hits OOM (reserve was added). Needs: free title textures on leaving the menu,
   shrink Role further (move `Show` out, int8 small fields) or a custom pool
   allocator for Save vectors, LRU cap for smap tiles.
2. **MainScene layers**: 5 x 480x480 int16 (460 KB each) loaded fully in
   MainScene's constructor — must become SD-backed tile lookups.
3. Fonts render at 0.1875x logical size (4-6 px) — UI text scale needs a boost.
4. Audio: ES8311 + I2S output implemented in `main/sdl3_audio.cpp`; 
   music is pre-rendered on the host (`tools/xmi2wav.py`: LEGEND XMI -> MIDI ->
   WAV via fluidsynth) to SD `music/N.wav`, SFX are the LEGEND WAVs in SD
   `sound/` (lazy-loaded, streamed from SD to keep the scene heap free).

## Flash layout / main-map data (kysdata)

`partitions.csv`: app0 (Launcher) at 0x10000; `flippe` (ota_0, adv_kys app) at
0x170000..0x530000 (0x3c0000); `kysdata` (data 0x40) at 0x530000..0x800000
(0x2d0000).  The main map's 5 layers + mmap tile textures + dx/dy table are
packed into a single blob (`tools/pack_mapdata.py <LEGEND> <mmap dir> out.bin`)
stored in `kysdata` and read through `esp_partition_mmap` (no RAM, no SD).

Flashing needs three images:

```sh
esptool.py --chip esp32s3 -p /dev/ttyACM0 write_flash \
    0x8000 build/partition_table/partition-table.bin \
    0x170000 build/adv_kys.bin \
    0x530000 kysdata.bin
```
