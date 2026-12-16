// Shared types and small helpers for the flight game port.
#pragma once

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define PI_F 3.14159265358979f

// Render resolution; the panel is 240x135 so this is shown at 2x (last row clipped).
#define FB_W 120
#define FB_H 68

#define EMPTY_COLOR 0u
#define FAR_DEPTH ((int16_t)32767)
// Depth buffers use signed 16-bit fixed point (scale 16, saturating).
static inline int16_t depth_pack(float v) {
    float s = v * 16.0f;
    if(s >= 32767.0f) return (int16_t)32767;
    if(s <= -32768.0f) return (int16_t)-32768;
    return (int16_t)(s + (s >= 0 ? 0.5f : -0.5f));
}

static inline uint32_t rgb(int r, int g, int b) {
    return 0xFF000000u | ((uint32_t)(b & 255) << 16) | ((uint32_t)(g & 255) << 8) | (uint32_t)(r & 255);
}

static inline uint32_t tint_color(uint32_t c, float red, float green, float blue) {
    return rgb((int)((c & 255) * red), (int)((((c >> 8) & 255)) * green),
               (int)((((c >> 16) & 255)) * blue));
}

static inline uint32_t mix_color(uint32_t a, uint32_t b, int amount) {
    int keep = 256 - amount;
    uint32_t rb = ((((a >> 16) & 255) * keep + ((b >> 16) & 255) * amount) >> 8) & 255;
    uint32_t gb = ((((a >> 8) & 255) * keep + ((b >> 8) & 255) * amount) >> 8) & 255;
    uint32_t bb = (((a & 255) * keep + (b & 255) * amount) >> 8) & 255;
    return 0xFF000000u | (rb << 16) | (gb << 8) | bb;
}

static const uint8_t BAYER4[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};

static inline float clampf(float v, float lo, float hi) {
    return v < lo ? lo : v > hi ? hi : v;
}

static inline int clampi(int v, int lo, int hi) {
    return v < lo ? lo : v > hi ? hi : v;
}

static inline float wrapf(float angle) {
    return angle - (float)(PI_F * 2.0) * roundf(angle / (float)(PI_F * 2.0));
}

// ESP32-S3 has no hardware single-precision divide: every `/` becomes a
// slow __divsf3 libgcc call (~100+ cycles). Newton-Raphson reciprocal using
// the hardware FPU is ~10x faster and accurate to ~1e-6 for positive x.
static inline float fast_recip(float x) {
    union {
        float f;
        uint32_t u;
    } v;
    v.f = x;
    v.u = 0x7EF311C3u - v.u;
    float r = v.f;
    r = r * (2.0f - x * r);
    r = r * (2.0f - x * r);
    return r;
}

static inline int js_round(float v) {
    // Same as lroundf for our range, but avoids a libm call per cell.
    return (int)(v + (v >= 0.0f ? 0.5f : -0.5f));
}

static inline int js_floor(float v) {
    int i = (int)v;
    return (v < 0 && v != (float)i) ? i - 1 : i;
}

static inline int js_ceil(float v) {
    int i = (int)v;
    return (v > 0 && v != (float)i) ? i + 1 : i;
}

typedef struct {
    int width, height;
    uint32_t* color;
    int16_t* depth;
    uint8_t* mask;
} Fb;

typedef struct {
    float x, y, alt;
    float heading;
    float persp, tilt, zoom;
    float cx, cy;
    float sin_, cos_;
    float sx, sy, scale, depth;
} Cam;

void fb_alloc(Fb* fb, int max_w, int max_h);
void fb_set_size(Fb* fb, int w, int h);
void fb_clear(Fb* fb);

// ── world
#define WORLD_SHIFT 10
#define WORLD_SIZE (1u << WORLD_SHIFT)
#define WORLD_MASK (WORLD_SIZE - 1u)
#define GROUND_MAX 34
#define CLOUD_SHIFT 9
#define CLOUD_SIZE (1u << CLOUD_SHIFT)
#define CLOUD_MASK (CLOUD_SIZE - 1u)
#define CLOUD_BASE 46
#define CLOUD_LAYERS 6
#define TOP_Z (CLOUD_BASE + CLOUD_LAYERS)
#define SUN_X 0.55f
#define SUN_Y 0.4f

enum {
    MAT_DEEP = 0, MAT_SEA = 1, MAT_SHALLOW = 2, MAT_SURF = 3, MAT_SAND = 4,
    MAT_GRASS = 5, MAT_GRASS_DARK = 6, MAT_GRASS_LIGHT = 7, MAT_TREE = 8, MAT_CROWN = 9,
    MAT_ROCK = 10, MAT_ROCK_DARK = 11, MAT_SNOW = 12,
    MAT_COUNT = 13,
    WATER_BELOW = MAT_SAND,
};

typedef struct {
    uint32_t topLit[MAT_COUNT], topShade[MAT_COUNT], sideLit[MAT_COUNT], sideShade[MAT_COUNT];
    uint32_t cloudTop[CLOUD_LAYERS + 1], cloudSide[CLOUD_LAYERS + 1];
    uint32_t cloudUnder, haze, foam, glint;
    uint32_t sky[8];
    uint32_t trail[3];
} Palette;

typedef struct {
    uint32_t seed;
    const uint16_t* cells;
    const uint8_t* cloudMap;
    const uint8_t* mip;
    const uint8_t* mip8;
    uint8_t* cloudBits;
    int spawnX, spawnY;
    Palette palette;
} World;

void world_init(World* w);

// Tiled 16x16 layout: diagonal screen rays reuse a handful of flash cache lines.
static inline uint16_t world_cell(const World* w, int gx, int gy) {
    uint32_t x = (uint32_t)gx & WORLD_MASK;
    uint32_t y = (uint32_t)gy & WORLD_MASK;
    uint32_t idx = (((y >> 4) << 6) | (x >> 4)) * 256u + (((y & 15u) << 4) | (x & 15u));
    return w->cells[idx];
}

static inline uint8_t world_cloud(const World* w, int cx, int cy) {
    uint32_t x = (uint32_t)cx & CLOUD_MASK;
    uint32_t y = (uint32_t)cy & CLOUD_MASK;
    uint32_t idx = (((y >> 4) << 5) | (x >> 4)) * 256u + ((y & 15u) << 4) + (x & 15u);
    return w->cloudMap[idx];
}

// 1-bit "any cloud here" map in RAM (16 KB, 2 cells per bit in x), built once.
static inline bool world_cloud_any(const World* w, int cx, int cy) {
    uint32_t idx = (((uint32_t)cy & CLOUD_MASK) << (CLOUD_SHIFT - 1)) |
                   (((uint32_t)cx & CLOUD_MASK) >> 1);
    return (w->cloudBits[idx >> 3] >> (idx & 7)) & 1;
}

static inline uint8_t world_ground_at(const World* w, float x, float y) {
    int xi = (int)x;
    int yi = (int)y;
    if(x < 0 && x != (float)xi) xi--;
    if(y < 0 && y != (float)yi) yi--;
    return (uint8_t)(world_cell(w, xi, yi) & 255);
}

// ── model / stack
typedef struct {
    int count;
    int8_t* a;
    int8_t* b;
    uint8_t* c;
} StackLayer;

typedef struct {
    int width, length, height;
    int pivotK, pivotZ;
    StackLayer layers[16];
    uint8_t* footprint;
    int cells;
    uint32_t colors[16];
    uint32_t outline;
    uint32_t flame[5];
    int nozzleCount, nozzleRadiusSet;
    float nozzleA[4], nozzleB[4], nozzleZ[4];
    float nozzleRadius;
    int wingCount;
    float wingA[4], wingB[4], wingZ[4];
} Model;

void model_init(Model* m);

typedef struct {
    float rx, ry, rz, fx, fy, fz, ux, uy, uz;
} Axes;

void stack_axes(float yaw, float roll, float pitch, Axes* out);

typedef struct {
    float x, y, z, yaw, roll, pitch, scale, spread, thrust, solid;
} Pose;

void draw_stack(Fb* fb, const Cam* cam, const Model* model, const Pose* pose, float time);

// ── camera
static inline void cam_init(Cam* cam) {
    memset(cam, 0, sizeof(*cam));
    cam->cos_ = 1;
    cam->tilt = 1;
    cam->zoom = 1;
}

bool cam_project(Cam* cam, float x, float y, float z);
float cam_horizon_row(const Cam* cam);
float cam_eye_distance(const Cam* cam);

typedef struct {
    float x, y, alt;
} Vec3;

typedef struct {
    float speed, boost, turnRate, bank, altitude, ceiling, clearance, viewSeconds, cameraFollow;
    float chaseDistance, chaseAngle, chaseWidth, cockpitLook, cockpitEye, cockpitLens, cockpitPitch,
        cockpitRoll, holdSeconds, rollSeconds, trailSeconds;
    float craftWidth;
} Tune;

void cam_aim(Cam* cam, float chase, float cockpit, const Vec3* look, float heading, float tilt,
             int width, int height, const Tune* tune);

// ── terrain
typedef struct {
    float x, y, z, cos_, sin_, across, along;
    const uint8_t* footprint;
    int width, length, pivotK;
} Caster;

void draw_world(Fb* fb, const Cam* cam, const World* world, float time, const Caster* caster);
void draw_sky(Fb* fb, const Cam* cam, const World* world, float span);

// ── roll
typedef struct {
    Fb fb;
    int cx, cy;
} Sheet;

#define SHEET_MAX_SIDE 140
#define SHEET_MAX_PIX 18496
#define SHEET_POOL_BYTES (SHEET_MAX_PIX * 6 + (SHEET_MAX_PIX + 7) / 8)
void sheet_alloc(Sheet* s, int frame_w, int frame_h, uint8_t* pool);
void terrain_init(uint8_t* pool);
void terrain_set_banked(bool banked);
void sheet_fit(Sheet* s, int width, int height, float cx, float cy, float angle);
void paste_rolled(Fb* fb, const Sheet* sheet, float cx, float cy, float angle);

// ── cockpit
typedef struct {
    float speed, altitude, heading, turn, climb, boost, roll, pitch, horizon;
    bool low, rolling, idle;
    float time;
} Gauges;

typedef struct {
    int width, height;
    int dash, hood, lip, letters, top;
    struct { int x, y, w, h; } tape;
    struct { int x, y, r, bezel; } ball;
    struct { int x, y, r; } dials[2];
    struct { int x, y, w, h; } map, data;
    struct { int w, h, y; } lamp;
    int px;
} CockpitPlan;

typedef struct {
    bool ready;
    CockpitPlan p;
    uint32_t* bow;
    int bowW, bowH;
    uint32_t* dash;
    int dashW, dashH;
} Cockpit;

void cockpit_init(Cockpit* c);
void cockpit_resize(Cockpit* c, int width, int height);
void cockpit_draw(Cockpit* c, Fb* fb, const Cam* cam, const World* world, float craftX,
                  float craftY, float craftYaw, const Gauges* g, float arrival);

// ── paint
typedef struct {
    int width, height;
    uint32_t* color;
} Layer;

void p_dot(Layer* to, int x, int y, uint32_t col);
void p_box(Layer* to, int x, int y, int w, int h, uint32_t col);
void p_line(Layer* to, float x0, float y0, float x1, float y1, uint32_t col);
void p_disc(Layer* to, int cx, int cy, float radius, uint32_t col);
void p_text(Layer* to, int x, int y, const char* word, uint32_t col, int size);
void p_number(Layer* to, int x, int y, float value, int digits, uint32_t col, int size);

// ── game
typedef struct Game Game;
Game* game_create(int width, int height);
void game_resize(Game* g, int width, int height);
void game_update(Game* g, float seconds);
Fb* game_render(Game* g);
void game_set_keys(Game* g, float turn, float climb, bool boost);
void game_next_view(Game* g);
void game_roll(Game* g);
void game_toggle_spread(Game* g);
void game_debug(Game* g);
