#include "game.h"

extern const uint8_t world_bin_start[] asm("_binary_world_bin_start");

static const int MAT_TOP[MAT_COUNT][3] = {
    {30, 96, 170},   {40, 118, 192},  {64, 154, 210},  {116, 206, 218}, {236, 216, 160},
    {104, 176, 62},  {78, 150, 54},   {142, 204, 86},  {46, 118, 58},   {72, 152, 68},
    {152, 144, 136}, {122, 114, 110}, {244, 248, 255},
};
static const int MAT_SIDE[MAT_COUNT][3] = {
    {30, 96, 170},   {40, 118, 192},  {64, 154, 210},  {116, 206, 218}, {198, 172, 116},
    {60, 120, 50},   {52, 106, 46},   {66, 130, 52},   {26, 76, 44},    {30, 84, 46},
    {100, 94, 94},   {88, 84, 86},    {184, 200, 226},
};

void world_init(World* w) {
    memset(w, 0, sizeof(*w));
    w->seed = 7;
    const uint8_t* p = world_bin_start;
    w->cells = (const uint16_t*)p;
    p += WORLD_SIZE * WORLD_SIZE * 2;
    w->cloudMap = p;
    p += CLOUD_SIZE * CLOUD_SIZE;
    w->mip = p;
    p += (WORLD_SIZE / 4) * (WORLD_SIZE / 4) * 10 / 8;
    w->mip8 = p;
    p += (WORLD_SIZE / 8) * (WORLD_SIZE / 8) * 10 / 8;
    w->spawnX = (int)(p[0] | (p[1] << 8));
    w->spawnY = (int)(p[2] | (p[3] << 8));

    // Build a 1-bit presence map of the cloud layer in static RAM (16 KB,
    // 2 cells per bit in x) so the raycaster rarely touches cloud flash.
    static uint8_t cloudBitsRam[(size_t)CLOUD_SIZE * CLOUD_SIZE / 8 / 2];
    memset(cloudBitsRam, 0, sizeof(cloudBitsRam));
    w->cloudBits = cloudBitsRam;
    for(int ty = 0; ty < CLOUD_SIZE / 16; ty++) {
        for(int tx = 0; tx < CLOUD_SIZE / 16; tx++) {
            const uint8_t* tile = w->cloudMap + ((size_t)ty * (CLOUD_SIZE / 16) + tx) * 256;
            for(int ly = 0; ly < 16; ly++) {
                int y = ty * 16 + ly;
                for(int lx = 0; lx < 16; lx++) {
                    if(!tile[ly * 16 + lx]) continue;
                    uint32_t idx = ((uint32_t)y << (CLOUD_SHIFT - 1)) |
                                   ((uint32_t)(tx * 16 + lx) >> 1);
                    cloudBitsRam[idx >> 3] |= (uint8_t)(1u << (idx & 7));
                }
            }
        }
    }

    Palette* pal = &w->palette;
    for(int m = 0; m < MAT_COUNT; m++) {
        pal->topLit[m] = rgb(MAT_TOP[m][0], MAT_TOP[m][1], MAT_TOP[m][2]);
        pal->sideLit[m] = rgb(MAT_SIDE[m][0], MAT_SIDE[m][1], MAT_SIDE[m][2]);
        pal->topShade[m] = tint_color(pal->topLit[m], 0.6f, 0.66f, 0.84f);
        pal->sideShade[m] = tint_color(pal->sideLit[m], 0.6f, 0.66f, 0.84f);
    }
    for(int k = 0; k <= CLOUD_LAYERS; k++) {
        float up = (float)k / CLOUD_LAYERS;
        float crown = (float)k / 3.0f;
        if(crown > 1) crown = 1;
        pal->cloudTop[k] = rgb((int)(220 + 35 * crown), (int)(232 + 23 * crown),
                               (int)(248 + 7 * crown));
        pal->cloudSide[k] = rgb((int)(160 + 44 * up), (int)(184 + 36 * up), (int)(224 + 18 * up));
    }
    pal->cloudUnder = rgb(134, 156, 198);
    pal->haze = rgb(190, 224, 246);
    pal->foam = rgb(240, 252, 255);
    pal->glint = rgb(232, 248, 255);
    const int low[3] = {200, 234, 250};
    const int mid[3] = {124, 192, 240};
    const int high[3] = {60, 140, 220};
    for(int i = 0; i < 8; i++) {
        float f = (float)i / 7.0f;
        const int* a = f < 0.5f ? low : mid;
        const int* b = f < 0.5f ? mid : high;
        float g = f < 0.5f ? f * 2 : f * 2 - 1;
        pal->sky[i] = rgb((int)(a[0] + (b[0] - a[0]) * g), (int)(a[1] + (b[1] - a[1]) * g),
                          (int)(a[2] + (b[2] - a[2]) * g));
    }
    pal->trail[0] = rgb(255, 255, 255);
    pal->trail[1] = rgb(216, 234, 250);
    pal->trail[2] = rgb(174, 206, 240);
}
