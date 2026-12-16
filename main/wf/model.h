// Worldfight models: the rocket ship, the player's fighter, and the enemy fighter.
#pragma once
#include "kit.h"

struct NozzlePos { float a, b, z; };

struct ModelLayer {
    std::vector<int8_t> a, b;
    std::vector<uint8_t> c;
};

struct Model {
    int width = 0, length = 0, height = 0;
    int pivotK = 0, pivotZ = 0;
    std::vector<ModelLayer> layers;
    std::vector<uint8_t> footprint;
    int cells = 0;
    uint32_t colors[16] = {};
    int paletteSize = 0;
    uint32_t outline = 0;
    uint32_t flame[5] = {};
    NozzlePos guns[2] = {};
    int gunCount = 0;
    NozzlePos rails[2] = {};
    int railCount = 0;
    NozzlePos nozzles[2] = {};
    int nozzleCount = 0;
    float nozzleRadius = 1.5f;
    NozzlePos wingtips[2] = {};
    int wingtipCount = 0;
};

static std::vector<uint8_t> shadeGridModel(const std::vector<uint8_t>& grid, int width, int length, int height, int glowFrom = 1000000) {
    auto at = [=](int i, int k, int z) { return (z * length + k) * width + i; };
    auto filled = [&](int i, int k, int z) {
        return i >= 0 && k >= 0 && z >= 0 && i < width && k < length && z < height && grid[at(i, k, z)] != 0;
    };
    std::vector<uint8_t> out(grid.size(), 0);
    for (int z = 0; z < height; ++z) {
        for (int k = 0; k < length; ++k) {
            for (int i = 0; i < width; ++i) {
                int kind = grid[at(i, k, z)];
                if (!kind) continue;
                if (kind >= glowFrom) { out[at(i, k, z)] = (uint8_t)kind; continue; }
                int nx = (filled(i + 1, k, z) ? 0 : 1) - (filled(i - 1, k, z) ? 0 : 1);
                int ny = (filled(i, k + 1, z) ? 0 : 1) - (filled(i, k - 1, z) ? 0 : 1);
                int nz = (filled(i, k, z + 1) ? 0 : 1) - (filled(i, k, z - 1) ? 0 : 1);
                float size = sqrtf((float)(nx * nx + ny * ny + nz * nz));
                float facing = size != 0.0f ? (-0.42f * nx - 0.28f * ny + 0.86f * nz) / size : 0.0f;
                out[at(i, k, z)] = (uint8_t)(kind + (facing > 0.5f ? 2 : facing < -0.05f ? 0 : 1));
            }
        }
    }
    return out;
}

static Model buildModel(const std::vector<uint8_t>& grid, int width, int length, int height, int pivotK, int pivotZ,
                        const int (*palette)[3], int paletteCount, const int* outlineRGB,
                        const int (*flameRGB)[3] = nullptr) {
    Model m;
    m.width = width; m.length = length; m.height = height;
    m.pivotK = pivotK; m.pivotZ = pivotZ;
    m.footprint.assign((size_t)width * length, 0);
    m.layers.resize(height);
    float mid = (width - 1) / 2.0f;
    int cells = 0;
    auto filled = [&](int i, int k, int z) {
        return i >= 0 && k >= 0 && z >= 0 && i < width && k < length && z < height &&
               grid[(z * length + k) * width + i] != 0;
    };
    for (int z = 0; z < height; ++z) {
        ModelLayer& layer = m.layers[z];
        for (int k = 0; k < length; ++k) {
            for (int i = 0; i < width; ++i) {
                int v = grid[(z * length + k) * width + i];
                if (!v) continue;
                m.footprint[(size_t)k * width + i] = 1;
                if (filled(i + 1, k, z) && filled(i - 1, k, z) &&
                    filled(i, k + 1, z) && filled(i, k - 1, z) &&
                    filled(i, k, z + 1) && filled(i, k, z - 1))
                    continue;
                layer.a.push_back((int8_t)(i - (int)mid));
                layer.b.push_back((int8_t)(pivotK - k));
                layer.c.push_back((uint8_t)v);
            }
        }
        cells += (int)layer.c.size();
    }
    m.cells = cells;
    m.paletteSize = paletteCount;
    for (int i = 0; i < 16; ++i) m.colors[i] = 0;
    for (int i = 1; i < paletteCount && i < 16; ++i)
        m.colors[i] = rgb(palette[i][0], palette[i][1], palette[i][2]);
    m.outline = rgb(outlineRGB ? outlineRGB[0] : 20, outlineRGB ? outlineRGB[1] : 24, outlineRGB ? outlineRGB[2] : 40);
    const int DEFAULT_FLAME[5][3] = {{255,250,222},{255,216,112},{255,152,48},{234,86,28},{152,46,38}};
    const int (*fl) [3] = flameRGB ? flameRGB : DEFAULT_FLAME;
    for (int i = 0; i < 5; ++i) m.flame[i] = rgb(fl[i][0], fl[i][1], fl[i][2]);
    return m;
}

// ── rocket ship ─────────────────────────────────────────────────────────────
static const int WF_SHIP_PALETTE[14][3] = {
    {0,0,0},
    {148,156,176}, {208,214,224}, {250,250,246},
    {150,30,44}, {212,52,50}, {248,96,70},
    {22,78,112}, {48,140,176}, {124,210,230},
    {38,40,50}, {66,68,80}, {98,102,114},
    {255,198,98},
};
static const int WF_RIVAL_PALETTE[14][3] = {
    {0,0,0},
    {44,50,68}, {74,82,104}, {112,122,146},
    {150,108,14}, {222,172,30}, {255,226,84},
    {110,20,34}, {190,40,48}, {250,104,90},
    {26,26,34}, {48,50,60}, {76,80,92},
    {150,255,236},
};
static const int WF_RIVAL_FLAME[5][3] = {{236,255,250},{150,255,236},{70,214,226},{44,136,214},{48,70,160}};

static constexpr int WF_CRAFT_W = 21, WF_CRAFT_L = 38, WF_CRAFT_H = 13;

static std::vector<uint8_t> sculptShip() {
    std::vector<uint8_t> grid(WF_CRAFT_W * WF_CRAFT_L * WF_CRAFT_H, 0);
    float mid = (WF_CRAFT_W - 1) / 2.0f;
    int core = 6;
    auto put = [&](int a, int k, int z, uint8_t kind) {
        if (k < 0 || k >= WF_CRAFT_L || z < 0 || z >= WF_CRAFT_H || fabsf((float)a) > mid) return;
        grid[(z * WF_CRAFT_L + k) * WF_CRAFT_W + (int)mid + a] = kind;
        grid[(z * WF_CRAFT_L + k) * WF_CRAFT_W + (int)mid - a] = kind;
    };
    for (int k = 0; k < 34; ++k) {
        float radius = (k < 11 ? 3.7f * powf(sinf(((k + 0.6f) / 11.6f) * PI_F * 0.5f), 0.8f) : 3.7f) - fmaxf(0.0f, k - 29) * 0.16f;
        uint8_t kind = (k < 7 || k == 19 || k == 20) ? 4 : 1;
        for (int z = 0; z < WF_CRAFT_H; ++z) {
            for (int a = 0; a <= (int)mid; ++a) {
                if (a * a + (z - core) * (z - core) <= radius * radius) put(a, k, z, kind);
            }
        }
    }
    for (int k = 9; k <= 14; ++k) {
        for (int a = 0; a <= 2; ++a) {
            float x = a / 2.2f, y = (k - 11.5f) / 2.8f;
            if (x * x + y * y <= 1.0f) {
                put(a, k, core + 3, 7);
                if (a <= 1) put(a, k, core + 4, 7);
            }
        }
    }
    for (int k = 22; k <= 35; ++k) {
        float out = fminf(6.4f, (k - 22) * 0.62f) - fmaxf(0.0f, k - 33) * 1.6f;
        for (int a = 3; (float)a <= 3.4f + out; ++a) {
            put(a, k, core, 4);
            if (a < 6) put(a, k, core - 1, 4);
        }
        int tall = (int)fminf(3.0f, floorf((k - 23) * 0.5f)) - (int)fmaxf(0.0f, k - 33);
        for (int n = 0; n <= tall; ++n) { put(0, k, core + 3 + n, 4); put(0, k, core - 3 - n, 4); }
    }
    for (int k = 33; k <= 37; ++k) {
        for (int z = 0; z < WF_CRAFT_H; ++z) {
            for (int a = 0; a <= 4; ++a) {
                float far = sqrtf((float)(a * a + (z - core) * (z - core)));
                if (far > 2.2f + (k - 33) * 0.28f) continue;
                put(a, k, z, (k == 37 && far < 1.5f) ? 13 : 10);
            }
        }
    }
    return grid;
}

static Model buildCraft() {
    std::vector<uint8_t> raw = sculptShip();
    std::vector<uint8_t> shaded = shadeGridModel(raw, WF_CRAFT_W, WF_CRAFT_L, WF_CRAFT_H, 13);
    Model m = buildModel(shaded, WF_CRAFT_W, WF_CRAFT_L, WF_CRAFT_H, 19, 6, WF_SHIP_PALETTE, 14, nullptr);
    m.nozzles[0] = {0.0f, 19.0f - 37.6f, 0.0f}; m.nozzleCount = 1; m.nozzleRadius = 2.4f;
    m.wingtips[0] = {-9.0f, 19.0f - 34.0f, 0.0f};
    m.wingtips[1] = { 9.0f, 19.0f - 34.0f, 0.0f};
    m.wingtipCount = 2;
    return m;
}

// ── player fighter ──────────────────────────────────────────────────────────
static constexpr int WF_PLANE_W = 27, WF_PLANE_L = 36, WF_PLANE_H = 10;

static std::vector<uint8_t> sculptPlane() {
    int width = WF_PLANE_W, length = WF_PLANE_L, height = WF_PLANE_H;
    std::vector<uint8_t> grid(width * length * height, 0);
    float mid = (width - 1) / 2.0f;
    auto put = [&](int a, int k, int z, uint8_t kind) {
        if (k < 0 || k >= length || z < 0 || z >= height || a < 0 || a > (int)mid) return;
        grid[(z * length + k) * width + (int)mid + a] = kind;
        grid[(z * length + k) * width + (int)mid - a] = kind;
    };
    int core = 3;
    for (int k = 0; k < 34; ++k) {
        float grow = sinf((fminf((float)(k + 1), 11.0f) / 11.0f) * PI_F * 0.5f);
        float wide = (0.5f + 2.3f * grow) - fmaxf(0.0f, (float)(k - 29)) * 0.12f;
        float tall = 0.5f + 1.7f * grow;
        for (int z = 0; z < height; ++z) {
            for (int a = 0; a <= 3; ++a) {
                float da = a / wide, dz = (z - core) / tall;
                if (da * da + dz * dz <= 1.0f) put(a, k, z, k < 4 ? 4 : 1);
            }
        }
    }
    for (int k = 6; k <= 14; ++k) {
        for (int a = 0; a <= 1; ++a) {
            float x = a / 1.7f, y = (k - 10) / 4.2f;
            if (x * x + y * y <= 1.0f) put(a, k, core + 3, 7);
        }
        if (k >= 8 && k <= 12) put(0, k, core + 4, 7);
    }
    for (int k = 11; k <= 18; ++k) { put(3, k, core, 10); put(3, k, core - 1, 10); }
    for (int a = 3; a <= 12; ++a) {
        int lead = (int)ceilf(13.0f + (a - 3) * 1.25f);
        int trail = (int)floorf(27.0f + (a - 3) * 0.25f);
        for (int k = lead; k <= trail; ++k) {
            put(a, k, core, a >= 11 ? 4 : 1);
            if (a <= 6 && k > lead) put(a, k, core - 1, 1);
        }
    }
    for (int k = 22; k <= 31; ++k) put(12, k, core, k < 24 ? 10 : 4);
    for (int a = 3; a <= 7; ++a) {
        int lead = (int)ceilf(29.0f + (a - 3) * 0.9f);
        for (int k = lead; k <= 34; ++k) put(a, k, core, a == 7 ? 4 : 1);
    }
    for (int k = 26; k <= 33; ++k) {
        int tall = (int)fminf(4.0f, floorf((k - 25) * 0.75f));
        for (int n = 0; n < tall; ++n) put(n >= 2 ? 3 : 2, k, core + 3 + n, n == tall - 1 ? 4 : 1);
    }
    for (int k = 31; k <= 35; ++k)
        for (int z = core - 1; z <= core + 1; ++z)
            for (int a = 1; a <= 2; ++a) put(a, k, z, (k == 35 && z == core) ? 13 : 10);
    return grid;
}

static Model buildPlane() {
    std::vector<uint8_t> raw = sculptPlane();
    std::vector<uint8_t> shaded = shadeGridModel(raw, WF_PLANE_W, WF_PLANE_L, WF_PLANE_H, 13);
    Model m = buildModel(shaded, WF_PLANE_W, WF_PLANE_L, WF_PLANE_H, 19, 3, WF_SHIP_PALETTE, 14, nullptr);
    m.nozzles[0] = {-1.5f, 19.0f - 35.6f, 0.0f};
    m.nozzles[1] = { 1.5f, 19.0f - 35.6f, 0.0f};
    m.nozzleCount = 2; m.nozzleRadius = 1.5f;
    m.wingtips[0] = {-12.0f, 19.0f - 30.0f, 0.0f};
    m.wingtips[1] = { 12.0f, 19.0f - 30.0f, 0.0f};
    m.wingtipCount = 2;
    m.guns[0] = {-4.0f, 19.0f - 14.0f, -1.0f};
    m.guns[1] = { 4.0f, 19.0f - 14.0f, -1.0f};
    m.gunCount = 2;
    m.rails[0] = {-12.0f, 19.0f - 24.0f, -1.0f};
    m.rails[1] = { 12.0f, 19.0f - 24.0f, -1.0f};
    m.railCount = 2;
    return m;
}

// ── enemy fighter ───────────────────────────────────────────────────────────
static constexpr int WF_RIVAL_W = 25, WF_RIVAL_L = 32, WF_RIVAL_H = 11;

static std::vector<uint8_t> sculptRival() {
    int width = WF_RIVAL_W, length = WF_RIVAL_L, height = WF_RIVAL_H;
    std::vector<uint8_t> grid(width * length * height, 0);
    float mid = (width - 1) / 2.0f;
    auto put = [&](int a, int k, int z, uint8_t kind) {
        if (k < 0 || k >= length || z < 0 || z >= height || a < 0 || a > (int)mid) return;
        grid[(z * length + k) * width + (int)mid + a] = kind;
        grid[(z * length + k) * width + (int)mid - a] = kind;
    };
    int core = 3;
    for (int k = 0; k < 30; ++k) {
        float grow = sinf((fminf((float)(k + 1), 14.0f) / 14.0f) * PI_F * 0.5f);
        float wide = 0.4f + 1.9f * grow;
        float tall = 0.4f + 1.7f * grow;
        for (int z = 0; z < height; ++z) {
            for (int a = 0; a <= 2; ++a) {
                float da = a / wide, dz = (z - core) / tall;
                if (da * da + dz * dz <= 1.0f) put(a, k, z, 1);
            }
        }
    }
    for (int k = 9; k <= 14; ++k) { put(0, k, core + 3, 7); if (k < 14) put(1, k, core + 2, 7); }
    for (int a = 2; a <= 5; ++a)
        for (int k = (int)ceilf(5.0f + (a - 2) * 0.9f); k <= 8; ++k) put(a, k, core, 4);
    for (int a = 2; a <= 11; ++a) {
        int lead = (int)ceilf(10.0f + (a - 2) * 1.9f);
        for (int k = lead; k <= 28; ++k) {
            put(a, k, core, (k <= lead + 1 || a == 11) ? 4 : 1);
            if (a <= 5 && k > lead + 2) put(a, k, core - 1, 1);
        }
    }
    for (int k = 25; k <= 28; ++k) put(11, k, core + 1, 4);
    for (int k = 20; k <= 30; ++k) {
        int tall = (int)fminf(5.0f, floorf((k - 19) * 0.8f)) - (int)fmaxf(0.0f, k - 29) * 2;
        for (int n = 0; n < tall; ++n) put(0, k, core + 3 + n, n >= tall - 1 ? 4 : 1);
    }
    for (int k = 28; k <= 31; ++k)
        for (int z = core - 2; z <= core + 2; ++z)
            for (int a = 0; a <= 2; ++a) {
                float far = sqrtf((float)(a * a + (z - core) * (z - core)));
                if (far <= 2.3f) put(a, k, z, (k == 31 && far < 1.5f) ? 13 : 10);
            }
    return grid;
}

static Model buildRival() {
    std::vector<uint8_t> raw = sculptRival();
    std::vector<uint8_t> shaded = shadeGridModel(raw, WF_RIVAL_W, WF_RIVAL_L, WF_RIVAL_H, 13);
    const int OUTLINE[3] = {58, 14, 30};
    Model m = buildModel(shaded, WF_RIVAL_W, WF_RIVAL_L, WF_RIVAL_H, 18, 3, WF_RIVAL_PALETTE, 14, OUTLINE, WF_RIVAL_FLAME);
    m.nozzles[0] = {0.0f, 18.0f - 31.6f, 0.0f}; m.nozzleCount = 1; m.nozzleRadius = 2.0f;
    m.wingtips[0] = {-11.0f, 18.0f - 28.0f, 0.0f};
    m.wingtips[1] = { 11.0f, 18.0f - 28.0f, 0.0f};
    m.wingtipCount = 2;
    return m;
}

static Model flashOf(const Model& model, int r = 255, int g = 255, int b = 255) {
    Model out = model;
    for (int i = 1; i < 16; ++i) out.colors[i] = rgb(r, g, b);
    return out;
}
