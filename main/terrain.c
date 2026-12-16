#include "game.h"
#ifdef ESP_PLATFORM
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#endif

#define VIEW_DISTANCE 1200.0f
#define FOG_START 260.0f
#define FOG_BANDS 8.0f
#define CLOUD_DRIFT_X 6.0f
#define CLOUD_DRIFT_Y 2.5f


static inline int hash_cell(int x, int y) {
    uint32_t h = ((uint32_t)x * 0x27d4eb2dU) ^ ((uint32_t)y * 0x165667b1U);
    h = (h ^ (h >> 15)) * 0x85ebca6bU;
    h ^= h >> 13;
    return (int)(h & 255);
}

static inline int ifloor(float v) {
    int i = (int)v;
    return (v < 0 && v != (float)i) ? i - 1 : i;
}

static inline int iround(float v) {
    return (int)lroundf(v);
}

static uint8_t* mipPool;
static bool mipValid;
static bool terrainBanked;
static uint8_t mip8Ram[20484] __attribute__((aligned(4)));
static bool mip8Ready;

#ifdef ESP_PLATFORM
static void terrain_worker(void* arg);
static SemaphoreHandle_t terrainStart, terrainDone;
static TaskHandle_t terrainTask;
#endif

void terrain_init(uint8_t* pool) {
    mipPool = pool;
    mipValid = false;
    terrainBanked = false;
    mip8Ready = false;
#ifdef ESP_PLATFORM
    if(!terrainTask) {
        terrainStart = xSemaphoreCreateBinary();
        terrainDone = xSemaphoreCreateBinary();
        xTaskCreatePinnedToCore(terrain_worker, "terrain", 6144, NULL, 5, &terrainTask, 1);
    }
#endif
}

void terrain_set_banked(bool banked) {
    terrainBanked = banked;
    if(banked) mipValid = false; // roll sheet reuses the pool
}

static inline uint16_t unpack_mip(const uint8_t* base, uint32_t mi) {
    uint32_t bit = mi * 10u;
    uint32_t byte = bit >> 3;
    uint32_t v = base[byte] | ((uint32_t)base[byte + 1] << 8) |
                 ((uint32_t)base[byte + 2] << 16);
    v = (v >> (bit & 7u)) & 1023u;
    return (uint16_t)((v & 63u) | ((v >> 6) << 8));
}

static inline uint16_t mip_cell(const World* w, uint32_t ux, uint32_t uy) {
    (void)w;
    return unpack_mip(mipPool, ((uy >> 2) << 8) | (ux >> 2));
}

static inline uint16_t mip8_cell(const World* w, uint32_t ux, uint32_t uy) {
    (void)w;
    return unpack_mip(mip8Ram, (((uy >> 3) & 127u) << 7) | ((ux >> 3) & 127u));
}

#define SFX c0
#define DRAW_FN draw_world_range_c0
#include "terrain_core.inc"
#undef SFX
#undef DRAW_FN
#define SFX c1
#define DRAW_FN draw_world_range_c1
#include "terrain_core.inc"
#undef SFX
#undef DRAW_FN


#ifdef ESP_PLATFORM
typedef struct {
    Fb* fb;
    const Cam* cam;
    const World* world;
    float time;
    const Caster* caster;
    int px0, px1;
} TerrainJob;

static TerrainJob tjob;

static void terrain_worker(void* arg) {
    (void)arg;
    for(;;) {
        if(xSemaphoreTake(terrainStart, portMAX_DELAY) == pdTRUE) {
            draw_world_range_c1(tjob.fb, tjob.cam, tjob.world, tjob.time, tjob.caster, tjob.px0,
                                tjob.px1);
            xSemaphoreGive(terrainDone);
        }
    }
}
#endif

void draw_world(Fb* fb, const Cam* cam, const World* world, float time, const Caster* caster) {
    if(!terrainBanked && !mipValid) {
        memcpy(mipPool, world->mip, 81920);
        mipValid = true;
    }
    if(!mip8Ready) {
        memcpy(mip8Ram, world->mip8, 20480);
        mip8Ready = true;
    }
#ifdef ESP_PLATFORM
    int W = fb->width;
    if(terrainTask && W >= 16 && W < 200) {
        int split = W / 2;
        tjob.fb = fb;
        tjob.cam = cam;
        tjob.world = world;
        tjob.time = time;
        tjob.caster = caster;
        tjob.px0 = split;
        tjob.px1 = W;
        xSemaphoreGive(terrainStart);
        draw_world_range_c0(fb, cam, world, time, caster, 0, split);
        xSemaphoreTake(terrainDone, portMAX_DELAY);
        return;
    }
#endif
    draw_world_range_c0(fb, cam, world, time, caster, 0, fb->width);
}

void draw_sky(Fb* fb, const Cam* cam, const World* world, float span) {
    int W = fb->width, H = fb->height;
    uint32_t* color = fb->color;
    const uint32_t* sky = world->palette.sky;
    uint32_t haze = world->palette.haze;
    int horizon = (int)floorf(cam_horizon_row(cam));
    if(horizon > H) horizon = H;
    const int bands = 8;
    for(int y = 0; y < H; y++) {
        int o = y * W;
        if(y >= horizon) {
            for(int x = 0; x < W; x++, o++) {
                if(color[o] == EMPTY_COLOR) color[o] = haze;
            }
            continue;
        }
        float t = ((float)(horizon - y) / span) * (bands - 1);
        int band = (int)t;
        float edge = (t - band - 0.65f) * 3;
        for(int x = 0; x < W; x++, o++) {
            if(color[o] != EMPTY_COLOR) continue;
            int b = band;
            if(edge > 0 && edge * 16 > BAYER4[((y & 3) << 2) | (x & 3)]) b++;
            color[o] = sky[b >= bands ? bands - 1 : b];
        }
    }
}
