#include "game.h"

#define CRAFT_W 31
#define CRAFT_L 42
#define CRAFT_H 11

enum { HULL = 1, TRIM = 4, GLASS = 7, METAL = 10, GLOW = 13 };

static const int CRAFT_PALETTE[14][3] = {
    {0, 0, 0},
    {112, 120, 136}, {176, 182, 186}, {228, 230, 222},
    {118, 28, 42},   {178, 42, 46},   {228, 66, 56},
    {22, 78, 112},   {48, 140, 176},  {124, 210, 230},
    {38, 40, 50},    {66, 68, 80},    {98, 102, 114},
    {255, 198, 98},
};
static const int FLAME[5][3] = {
    {255, 250, 222}, {255, 216, 112}, {255, 152, 48}, {234, 86, 28}, {152, 46, 38},
};

static uint8_t craft_grid[CRAFT_W * CRAFT_L * CRAFT_H];

static void put_cell(uint8_t* grid, int a, int k, int z, uint8_t kind) {
    const int mid = (CRAFT_W - 1) / 2;
    if(k < 0 || k >= CRAFT_L || z < 0 || z >= CRAFT_H || abs(a) > mid) return;
    grid[(z * CRAFT_L + k) * CRAFT_W + mid + a] = kind;
    grid[(z * CRAFT_L + k) * CRAFT_W + mid - a] = kind;
}

static void sculpt(uint8_t* grid) {
    memset(grid, 0, CRAFT_W * CRAFT_L * CRAFT_H);
    const float mid = (CRAFT_W - 1) / 2.0f;

    for(int k = 0; k < 40; k++) {
        float nose = sinf(fminf(1, k / 12.0f) * PI_F * 0.5f);
        float rear = fminf(1, fmaxf(0, (k - 26) / 5.0f));
        float wide = 0.7f + 2.3f * nose + 1.2f * rear;
        float tall = 0.6f + 1.5f * nose - 0.4f * rear;
        for(int z = 0; z < CRAFT_H; z++) {
            for(int a = 0; a <= (int)mid; a++) {
                float ea = (a / wide), ez = (z - 4) / tall;
                if(ea * ea + ez * ez <= 1) put_cell(grid, a, k, z, HULL);
            }
        }
    }

    for(int k = 14; k <= 36; k++) {
        float span = k <= 31 ? 3 + (k - 14) * (11.5f / 17) : 14.5f;
        for(int a = 0; a <= (int)span; a++) {
            float trailing = 36 - a * (2.0f / 14.5f);
            if(k > trailing) continue;
            bool painted = a >= 12.5f || k > trailing - 1.5f;
            put_cell(grid, a, k, 3, painted ? TRIM : HULL);
            if(a <= span * 0.45f) put_cell(grid, a, k, 4, HULL);
        }
    }

    for(int k = 30; k <= 39; k++) {
        int top = 5 + (int)fminf(5, floorf((k - 30) * 0.9f));
        if(k > 37) top -= (k - 37) * 2;
        for(int z = 5; z <= top; z++) put_cell(grid, 5, k, z, z >= 9 ? TRIM : HULL);
    }

    for(int k = 5; k <= 16; k++) {
        for(int z = 5; z <= 8; z++) {
            for(int a = 0; a <= 2; a++) {
                float ea = a / 1.9f, ek = (k - 10.5f) / 4.8f, ez = (z - 4.6f) / 2.6f;
                if(ea * ea + ek * ek + ez * ez <= 1) put_cell(grid, a, k, z, GLASS);
            }
        }
    }

    for(int k = 38; k <= 41; k++) {
        for(int z = 2; z <= 6; z++) {
            for(int a = 0; a <= 4; a++) {
                float far = sqrtf((float)((a - 2) * (a - 2) + (z - 4) * (z - 4)));
                if(far > 1.8f) continue;
                put_cell(grid, a, k, z, (k == 41 && far < 0.9f) ? GLOW : METAL);
            }
        }
    }
}

static inline int gidx(int i, int k, int z) {
    return (z * CRAFT_L + k) * CRAFT_W + i;
}

static inline bool gfilled(const uint8_t* grid, int i, int k, int z) {
    return i >= 0 && k >= 0 && z >= 0 && i < CRAFT_W && k < CRAFT_L && z < CRAFT_H &&
           grid[gidx(i, k, z)] != 0;
}

static void shade_grid(const uint8_t* grid, uint8_t* out) {
    memset(out, 0, CRAFT_W * CRAFT_L * CRAFT_H);
    for(int z = 0; z < CRAFT_H; z++) {
        for(int k = 0; k < CRAFT_L; k++) {
            for(int i = 0; i < CRAFT_W; i++) {
                uint8_t kind = grid[gidx(i, k, z)];
                if(!kind) continue;
                if(kind >= GLOW) {
                    out[gidx(i, k, z)] = kind;
                    continue;
                }
                int nx = (gfilled(grid, i + 1, k, z) ? 0 : 1) - (gfilled(grid, i - 1, k, z) ? 0 : 1);
                int ny = (gfilled(grid, i, k + 1, z) ? 0 : 1) - (gfilled(grid, i, k - 1, z) ? 0 : 1);
                int nz = (gfilled(grid, i, k, z + 1) ? 0 : 1) - (gfilled(grid, i, k, z - 1) ? 0 : 1);
                float size = sqrtf((float)(nx * nx + ny * ny + nz * nz));
                float facing = size > 0 ? (-0.42f * nx - 0.28f * ny + 0.86f * nz) / size : 0;
                out[gidx(i, k, z)] = (uint8_t)(kind + (facing > 0.5f ? 2 : facing < -0.05f ? 0 : 1));
            }
        }
    }
}

void model_init(Model* m) {
    memset(m, 0, sizeof(*m));
    sculpt(craft_grid);
    uint8_t* sg = malloc(sizeof(craft_grid));
    shade_grid(craft_grid, sg);

    const int pivotK = 23, pivotZ = 4;
    m->width = CRAFT_W;
    m->length = CRAFT_L;
    m->height = CRAFT_H;
    m->pivotK = pivotK;
    m->pivotZ = pivotZ;
    m->footprint = calloc(CRAFT_W * CRAFT_L, 1);
    m->cells = 0;
    const float mid = (CRAFT_W - 1) / 2.0f;

    for(int z = 0; z < CRAFT_H; z++) {
        int count = 0;
        for(int k = 0; k < CRAFT_L; k++) {
            for(int i = 0; i < CRAFT_W; i++) {
                if(!sg[gidx(i, k, z)]) continue;
                bool interior = gfilled(craft_grid, i+1,k,z) && gfilled(craft_grid, i-1,k,z) &&
                    gfilled(craft_grid, i,k+1,z) && gfilled(craft_grid, i,k-1,z) &&
                    gfilled(craft_grid, i,k,z+1) && gfilled(craft_grid, i,k,z-1);
                if(!interior) count++;
            }
        }
        StackLayer* layer = &m->layers[z];
        layer->count = count;
        layer->a = malloc(count ? count : 1);
        layer->b = malloc(count ? count : 1);
        layer->c = malloc(count ? count : 1);
        int n = 0;
        for(int k = 0; k < CRAFT_L; k++) {
            for(int i = 0; i < CRAFT_W; i++) {
                uint8_t v = sg[gidx(i, k, z)];
                if(!v) continue;
                if(gfilled(craft_grid, i+1,k,z) && gfilled(craft_grid, i-1,k,z) &&
                   gfilled(craft_grid, i,k+1,z) && gfilled(craft_grid, i,k-1,z) &&
                   gfilled(craft_grid, i,k,z+1) && gfilled(craft_grid, i,k,z-1)) continue;
                layer->a[n] = (int8_t)(i - (int)mid);
                layer->b[n] = (int8_t)(pivotK - k);
                layer->c[n] = v;
                n++;
                m->footprint[k * CRAFT_W + i] = 1;
            }
        }
        m->cells += count;
    }
    free(sg);

    for(int i = 1; i < 14; i++) {
        m->colors[i] = rgb(CRAFT_PALETTE[i][0], CRAFT_PALETTE[i][1], CRAFT_PALETTE[i][2]);
    }
    m->outline = rgb(20, 24, 40);
    for(int i = 0; i < 5; i++) {
        m->flame[i] = rgb(FLAME[i][0], FLAME[i][1], FLAME[i][2]);
    }
    m->nozzleCount = 2;
    m->nozzleA[0] = -2;
    m->nozzleB[0] = pivotK - 41.6f;
    m->nozzleZ[0] = 4 - pivotZ;
    m->nozzleA[1] = 2;
    m->nozzleB[1] = pivotK - 41.6f;
    m->nozzleZ[1] = 4 - pivotZ;
    m->nozzleRadius = 1.5f;
    m->wingCount = 2;
    m->wingA[0] = -14;
    m->wingB[0] = pivotK - 33;
    m->wingZ[0] = 3 - pivotZ;
    m->wingA[1] = 14;
    m->wingB[1] = pivotK - 33;
    m->wingZ[1] = 3 - pivotZ;
}
