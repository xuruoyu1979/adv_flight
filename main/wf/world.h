// Worldfight world: the three real-world map levels (Earth, USA, San Francisco) for seed 7.
// The cell grid is packed offline by tools/gen_levels.mjs into main/levels.bin and mapped
// straight from raw flash at 0x1F0000 (no decompression, no full-level RAM copy).
#pragma once
#include "kit.h"
#include <vector>
#include <string.h>

#include "../platform.h"

static constexpr uint32_t WF_LEVEL_BYTES = 0x200000;
static constexpr uint32_t WF_CELLS_BYTES = 0x1E0000;
static constexpr uint32_t WF_MIPCELLS_BYTES = 0x20000;

static constexpr int WORLD_SHIFT = 10;
static constexpr int WORLD_SIZE = 1 << WORLD_SHIFT;
static constexpr int WORLD_MASK = WORLD_SIZE - 1;
static constexpr int GROUND_MAX = 34;

static constexpr int CLOUD_SHIFT = 9;
static constexpr int CLOUD_SIZE = 1 << CLOUD_SHIFT;
static constexpr int CLOUD_MASK = CLOUD_SIZE - 1;
static constexpr int CLOUD_BASE = 46;
static constexpr int CLOUD_LAYERS = 6;
static constexpr int TOP_Z = CLOUD_BASE + CLOUD_LAYERS;

static constexpr float SUN_X = 0.55f;
static constexpr float SUN_Y = 0.4f;
static constexpr int EDGE_FOG = 30;

enum Material {
    MAT_DEEP = 0, MAT_SEA = 1, MAT_SHALLOW = 2, MAT_SURF = 3, MAT_SAND = 4,
    MAT_GRASS = 5, MAT_GRASS_DARK = 6, MAT_GRASS_LIGHT = 7, MAT_TREE = 8, MAT_CROWN = 9,
    MAT_ROCK = 10, MAT_ROCK_DARK = 11, MAT_SNOW = 12,
    MAT_DUNE = 13, MAT_DUNE_DARK = 14, MAT_STEPPE = 15, MAT_BORDER = 16,
    MAT_STREET = 17, MAT_BLOCK = 18, MAT_BLOCK_WARM = 19, MAT_BLOCK_COOL = 20,
    MAT_TOWER = 21, MAT_TOWER_DARK = 22, MAT_STEEL = 23, MAT_FOG = 24,
    MAT_COUNT = 25
};
static constexpr int WATER_BELOW = MAT_SAND;

struct Palette {
    uint32_t topLit[MAT_COUNT], topShade[MAT_COUNT], sideLit[MAT_COUNT], sideShade[MAT_COUNT];
    uint32_t cloudTop[CLOUD_LAYERS + 1], cloudSide[CLOUD_LAYERS + 1];
    uint32_t cloudUnder, haze, foam, glint;
    uint32_t sky[8];
    uint32_t trail[3];
};

static Palette buildPalette() {
    static const int MATERIALS[MAT_COUNT][2][3] = {
        {{30,96,170},{30,96,170}}, {{40,118,192},{40,118,192}}, {{64,154,210},{64,154,210}},
        {{116,206,218},{116,206,218}}, {{236,216,160},{198,172,116}}, {{104,176,62},{60,120,50}},
        {{78,150,54},{52,106,46}}, {{142,204,86},{66,130,52}}, {{46,118,58},{26,76,44}},
        {{72,152,68},{30,84,46}}, {{152,144,136},{100,94,94}}, {{122,114,110},{88,84,86}},
        {{244,248,255},{184,200,226}}, {{232,196,124},{190,146,88}}, {{208,164,98},{168,122,76}},
        {{176,180,96},{124,130,70}}, {{70,60,78},{58,50,66}}, {{112,116,126},{84,88,100}},
        {{214,208,196},{150,146,150}}, {{226,190,160},{162,124,112}}, {{190,204,214},{122,140,160}},
        {{150,196,224},{70,110,150}}, {{108,150,190},{52,82,122}}, {{226,84,52},{168,52,44}},
        {{206,228,244},{206,228,244}},
    };
    Palette pal{};
    for (int m = 0; m < MAT_COUNT; ++m) {
        pal.topLit[m] = rgb(MATERIALS[m][0][0], MATERIALS[m][0][1], MATERIALS[m][0][2]);
        pal.sideLit[m] = rgb(MATERIALS[m][1][0], MATERIALS[m][1][1], MATERIALS[m][1][2]);
        pal.topShade[m] = tintColor(pal.topLit[m], 0.6f, 0.66f, 0.84f);
        pal.sideShade[m] = tintColor(pal.sideLit[m], 0.6f, 0.66f, 0.84f);
    }
    for (int k = 0; k <= CLOUD_LAYERS; ++k) {
        float up = (float)k / CLOUD_LAYERS;
        float crown = fminf(1.0f, (float)k / 3.0f);
        pal.cloudTop[k] = rgb((int)(220 + 35 * crown), (int)(232 + 23 * crown), (int)(248 + 7 * crown));
        pal.cloudSide[k] = rgb((int)(160 + 44 * up), (int)(184 + 36 * up), (int)(224 + 18 * up));
    }
    pal.cloudUnder = rgb(134, 156, 198);
    pal.haze = rgb(190, 224, 246);
    pal.foam = rgb(240, 252, 255);
    pal.glint = rgb(232, 248, 255);
    const float low[3] = {200, 234, 250};
    const float mid[3] = {124, 192, 240};
    const float high[3] = {60, 140, 220};
    for (int i = 0; i < 8; ++i) {
        float f = (float)i / 7.0f;
        const float* a = f < 0.5f ? low : mid;
        const float* b = f < 0.5f ? mid : high;
        float g = f < 0.5f ? f * 2.0f : f * 2.0f - 1.0f;
        pal.sky[i] = rgb((int)(a[0] + (b[0] - a[0]) * g), (int)(a[1] + (b[1] - a[1]) * g), (int)(a[2] + (b[2] - a[2]) * g));
    }
    pal.trail[0] = rgb(255, 255, 255);
    pal.trail[1] = rgb(216, 234, 250);
    pal.trail[2] = rgb(174, 206, 240);
    return pal;
}

struct MapSpec {
    const char* name;
    const char* label;
    bool wraps;
    bool city;
    double x0, y0, span;
    int size;
};

struct LevelSpec {
    const char* name;
    const char* label;
    bool city;
    bool wraps;
};

static const MapSpec WF_MAPS[3] = {
    {"EARTH", "USA", true, false, 0.0, 0.0, 1.0, 256},
    {"USA", "SF", false, false, 0.15003472222222222, 0.29927257734134194, 0.169375, 256},
    {"SAN FRANCISCO", "SF", false, true, 0.15940060763888889, 0.3859795842608773, 0.0009765625, 320},
};
static const LevelSpec LEVELS[3] = {
    {"EARTH", "", false, true},
    {"USA", "USA", false, false},
    {"SAN FRANCISCO", "SF", true, false},
};
static const int LEVEL_COUNT = 3;
// Seed 7 spawn points (from the kit's buildWorld(7)).
static const float WF_SPAWN[3][2] = {
    {85.33f, 441.64f},
    {83.76f, 625.90f},
    {162.47f, 604.13f},
};

struct World {
    int level = 0;
    Palette palette;
};

// Cell tiles are read from the SD card on demand through a small 16-entry cache
// (16 x 480 = 7.7 KB). The 4x cockpit/terrain minimap uses the mip table instead,
// so only a handful of full-resolution tiles are touched per frame.
static constexpr int WF_TILE_SLOTS = 16;
static uint32_t wfTileTag[WF_TILE_SLOTS];   // (level<<16 | tile) + 1, 0 = empty
static uint8_t wfTileData[WF_TILE_SLOTS][480];

static inline uint16_t cellAt(const World& w, int x, int y) {
    uint32_t ux = (uint32_t)x & WORLD_MASK;
    uint32_t uy = (uint32_t)y & WORLD_MASK;
    uint32_t tid = ((uy >> 4) << 6) | (ux >> 4);
    uint32_t key = ((uint32_t)w.level << 16) | tid;
    int slot = (int)(tid & (WF_TILE_SLOTS - 1));
    if (wfTileTag[slot] != key + 1) {
        uint32_t off = (uint32_t)w.level * WF_LEVEL_BYTES + tid * 480u;
        if (!platform_level_read(off, wfTileData[slot], 480)) {
            memset(wfTileData[slot], 0, 480);
            wfTileTag[slot] = 0;
        } else {
            wfTileTag[slot] = key + 1;
        }
    }
    uint32_t inner = ((uy & 15u) << 4) | (ux & 15u);
    uint32_t bit = inner * 15u;
    const uint8_t* p = wfTileData[slot] + (bit >> 3);
    uint32_t v = (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16);
    return (uint16_t)((v >> (bit & 7u)) & 0x7FFFu);
}

static void initWorlds(World worlds[3]) {
    Palette pal = buildPalette();
    for (int i = 0; i < 3; ++i) {
        worlds[i].level = i;
        worlds[i].palette = pal;
    }
    memset(wfTileTag, 0, sizeof(wfTileTag));
}

// Copy a level's 256x256 mip table (128 KB) from SD into the caller's RAM buffer.
static inline bool loadLevelMip(const World& w, uint16_t* dst) {
    return platform_level_read((uint32_t)w.level * WF_LEVEL_BYTES + WF_CELLS_BYTES,
                               dst, WF_MIPCELLS_BYTES);
}

static inline int groundAt(const World& world, float x, float y) {
    int xi = (int)floorf(x), yi = (int)floorf(y);
    return cellAt(world, xi, yi) & 63;
}
static inline int worldMaterial(const World& world, float x, float y) {
    int xi = (int)floorf(x), yi = (int)floorf(y);
    return (cellAt(world, xi, yi) >> 6) & 31;
}

static inline double acrossX(const MapSpec& from, const MapSpec& to, double x) {
    return ((from.x0 + (x / WORLD_SIZE) * from.span - to.x0) / to.span) * WORLD_SIZE;
}
static inline double acrossY(const MapSpec& from, const MapSpec& to, double y) {
    return ((from.y0 + (y / WORLD_SIZE) * from.span - to.y0) / to.span) * WORLD_SIZE;
}
