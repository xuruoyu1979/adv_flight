// Ported from sprite-stack-kit (examples/starter) — framebuffer, colours, RNG, pixel paint tools.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>
#include <algorithm>

static constexpr uint32_t EMPTY = 0;
static constexpr float FAR = 1e9f;
// Depth buffers use signed 16-bit fixed point (scale 16, saturating).
static constexpr int16_t FAR_DEPTH = 32767;
static inline int16_t depth_pack(float v) {
    float sc = v * 16.0f;
    if (sc >= 32767.0f) return (int16_t)32767;
    if (sc <= -32768.0f) return (int16_t)-32768;
    return (int16_t)(sc + (sc >= 0 ? 0.5f : -0.5f));
}
static inline void mask_set(uint8_t* m, int o) { m[o >> 3] |= (uint8_t)(1u << (o & 7)); }
static inline void mask_clr(uint8_t* m, int o) { m[o >> 3] &= (uint8_t)~(1u << (o & 7)); }
static inline int mask_get(const uint8_t* m, int o) { return (m[o >> 3] >> (o & 7)) & 1; }
static constexpr float PI_F = 3.14159265358979323846f;

static inline float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static inline int imin(int a, int b) { return a < b ? a : b; }
static inline int imax(int a, int b) { return a > b ? a : b; }
// Newton-Raphson reciprocal: ESP32-S3 has no hardware single-precision divide
// and every `/` becomes a slow __divsf3 call.
static inline float wf_recip(float x) {
    union { float f; uint32_t u; } v;
    v.f = x;
    v.u = 0x7EF311C3u - v.u;
    float r = v.f;
    r = r * (2.0f - x * r);
    r = r * (2.0f - x * r);
    return r;
}
static inline int fastFloor(float x) { int i = (int)x; return i - (x < (float)i ? 1 : 0); }
static inline int fastCeil(float x) { int i = (int)x; return i + (x > (float)i ? 1 : 0); }
static inline int jsround(float x) { return fastFloor(x + 0.5f); }
static inline float wrapAngle(float a) { return a - 2.0f * PI_F * roundf(a / (2.0f * PI_F)); }

static inline uint32_t rgb(int r, int g, int b) {
    return (255u << 24) | ((uint32_t)(b & 255) << 16) | ((uint32_t)(g & 255) << 8) | (uint32_t)(r & 255);
}
static inline uint32_t tintColor(uint32_t color, float red, float green, float blue) {
    return rgb((int)((color & 255) * red), (int)(((color >> 8) & 255) * green), (int)(((color >> 16) & 255) * blue));
}
static inline uint32_t mixColor(uint32_t a, uint32_t b, int amount) {
    int keep = 256 - amount;
    uint32_t r = (uint32_t)((((a & 255) * keep) + ((b & 255) * amount)) >> 8);
    uint32_t g = (uint32_t)(((((a >> 8) & 255) * keep) + (((b >> 8) & 255) * amount)) >> 8);
    uint32_t bl = (uint32_t)(((((a >> 16) & 255) * keep) + (((b >> 16) & 255) * amount)) >> 8);
    return (255u << 24) | (bl << 16) | (g << 8) | r;
}
static const int BAYER4[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };

struct Framebuffer {
    int width = 0, height = 0;
    std::vector<uint32_t> color;
    std::vector<int16_t> depth;
    std::vector<uint8_t> mask;

    void resize(int w, int h) {
        width = w < 8 ? 8 : w;
        height = h < 8 ? 8 : h;
        size_t n = (size_t)width * (size_t)height;
        color.assign(n, 0);
        depth.assign(n, FAR_DEPTH);
        mask.assign((n + 7) / 8, 0);
    }
    void clear() {
        size_t used = (size_t)width * (size_t)height;
        if (color.size() < used) color.resize(used);
        if (depth.size() < used) depth.resize(used);
        if (mask.size() < (used + 7) / 8) mask.resize((used + 7) / 8);
        std::fill(color.begin(), color.begin() + used, EMPTY);
        std::fill(depth.begin(), depth.begin() + used, FAR_DEPTH);
        std::fill(mask.begin(), mask.begin() + (used + 7) / 8, (uint8_t)0);
    }
    // Every pixel is either drawn by drawWorld (color + depth) or filled by drawSky
    // (color + FAR depth), so the frame only needs its colour buffer reset.
    void clearColor() {
        size_t used = (size_t)width * (size_t)height;
        if (color.size() < used) color.resize(used);
        if (depth.size() < used) depth.resize(used);
        if (mask.size() < (used + 7) / 8) mask.resize((used + 7) / 8);
        std::memset(color.data(), 0, used * sizeof(uint32_t));
        // drawSky fills EMPTY pixels without writing depth, so reset depth too.
        std::fill(depth.begin(), depth.begin() + used, FAR_DEPTH);
    }
};

// ── RNG ─────────────────────────────────────────────────────────────────────
struct Rng {
    uint32_t a;
    explicit Rng(uint32_t seed) : a(seed) {}
    float next() {
        a += 0x6d2b79f5u;
        uint32_t t = (a ^ (a >> 15)) * (a | 1u);
        t ^= t + ((t ^ (t >> 7)) * (t | 61u));
        return (float)((double)(t ^ (t >> 14)) / 4294967296.0);
    }
};

static inline int hash2i(int x, int y) {
    uint32_t h = ((uint32_t)x * 0x27d4eb2du) ^ ((uint32_t)y * 0x165667b1u);
    h = (h ^ (h >> 15)) * 0x85ebca6bu;
    h ^= h >> 13;
    return (int)(h & 255u);
}

static inline float smoothStep(float t) { return t * t * (3.0f - 2.0f * t); }

struct NoiseOctave { int cell; float strength; };

static inline std::vector<float> tileableNoise(int size, const std::vector<NoiseOctave>& octaves, Rng& rng) {
    std::vector<float> field((size_t)size * size, 0.0f);
    std::vector<int> lo(size), hi(size);
    std::vector<float> part(size);
    for (const auto& oc : octaves) {
        int cell = oc.cell;
        float strength = oc.strength;
        int n = size / cell;
        std::vector<float> lattice((size_t)n * n);
        for (size_t i = 0; i < lattice.size(); ++i) lattice[i] = rng.next();
        for (int x = 0; x < size; ++x) {
            float g = (float)x / (float)cell;
            int i = (int)floorf(g);
            lo[x] = ((i % n) + n) % n;
            hi[x] = ((i + 1) % n + n) % n;
            part[x] = smoothStep(g - (float)i);
        }
        for (int y = 0; y < size; ++y) {
            int rowA = lo[y] * n;
            int rowB = hi[y] * n;
            float fy = part[y];
            size_t row = (size_t)y * size;
            for (int x = 0; x < size; ++x) {
                float a = lattice[rowA + lo[x]];
                float b = lattice[rowB + lo[x]];
                float top = a + (lattice[rowA + hi[x]] - a) * part[x];
                float bottom = b + (lattice[rowB + hi[x]] - b) * part[x];
                field[row + x] += strength * (top + (bottom - top) * fy);
            }
        }
    }
    float mn = 1e30f, mx = -1e30f;
    for (float v : field) { if (v < mn) mn = v; if (v > mx) mx = v; }
    float scale = 1.0f / ((mx - mn) != 0.0f ? (mx - mn) : 1.0f);
    for (float& v : field) v = (v - mn) * scale;
    return field;
}

// ── paint helpers ───────────────────────────────────────────────────────────
static inline void pdot(uint32_t* color, int W, int H, int x, int y, uint32_t col) {
    if (x >= 0 && y >= 0 && x < W && y < H) color[(size_t)y * W + x] = col;
}
static inline void pbox(uint32_t* color, int W, int H, int x, int y, int w, int h, uint32_t col) {
    int x0 = x < 0 ? 0 : x;
    int y0 = y < 0 ? 0 : y;
    int x1 = x + w > W ? W : x + w;
    int y1 = y + h > H ? H : y + h;
    if (x1 < x0) x1 = x0;
    if (y1 < y0) y1 = y0;
    if (x0 >= W || y0 >= H) return;
    for (int row = y0; row < y1; ++row) {
        uint32_t* p = color + (size_t)row * W;
        for (int xx = x0; xx < x1; ++xx) p[xx] = col;
    }
}
static inline void pline(uint32_t* color, int W, int H, float x0, float y0, float x1, float y1, uint32_t col) {
    float dx = x1 - x0, dy = y1 - y0;
    float stepsf = fmaxf(1.0f, ceilf(fmaxf(fabsf(dx), fabsf(dy))));
    int steps = (int)stepsf;
    if (steps < 1) steps = 1;
    for (int i = 0; i <= steps; ++i) {
        pdot(color, W, H, jsround(x0 + dx * i / steps), jsround(y0 + dy * i / steps), col);
    }
}
static inline void pdisc(uint32_t* color, int W, int H, int cx, int cy, float radius, uint32_t col) {
    int reach = (int)ceilf(radius);
    for (int dy = -reach; dy <= reach; ++dy)
        for (int dx = -reach; dx <= reach; ++dx)
            if ((float)(dx * dx + dy * dy) <= radius * radius)
                pdot(color, W, H, cx + dx, cy + dy, col);
}
template <typename F>
static inline void pdiscShade(uint32_t* color, int W, int H, int cx, int cy, float radius, F shade) {
    int reach = (int)ceilf(radius);
    for (int dy = -reach; dy <= reach; ++dy)
        for (int dx = -reach; dx <= reach; ++dx)
            if ((float)(dx * dx + dy * dy) <= radius * radius)
                pdot(color, W, H, cx + dx, cy + dy, shade(dx, dy));
}

// 3x5 pixel font (full A-Z from the kit's paint.js)
static const char* GLYPH_SHAPES[128] = {};
struct GlyphInit {
    GlyphInit() {
        static const char* digits[10] = {
            "111101101101111","010110010010111","111001111100111","111001111001111","101101111001001",
            "111100111001111","111100111101111","111001001001001","111101111101111","111101111001111"
        };
        static const char* letters[26] = {
            "010101111101101","110101110101110","011100100100011","110101101101110","111100110100111",
            "111100110100100","011100101101011","101101111101101","111010010010111","001001001101010",
            "101101110101101","100100100100111","101111111101101","111101101101101","010101101101010",
            "110101110100100","010101101111011","110101110101101","011100010001110","111010010010010",
            "101101101101111","101101101101010","101101111111101","101101010101101","101101010010010",
            "111001010100111"
        };
        for (int i = 0; i < 10; ++i) GLYPH_SHAPES['0' + i] = digits[i];
        for (int i = 0; i < 26; ++i) GLYPH_SHAPES['A' + i] = letters[i];
        GLYPH_SHAPES[':'] = "000010000010000";
        GLYPH_SHAPES['-'] = "000000111000000";
        GLYPH_SHAPES['!'] = "010010010000010";
        GLYPH_SHAPES['.'] = "000000000000010";
    }
};
static const GlyphInit g_glyphInit;
static inline int glyphBits(int code) {
    if (code < 0 || code >= 128) return 0;
    const char* s = GLYPH_SHAPES[code];
    if (!s) return 0;
    int bits = 0;
    for (int i = 0; i < 15; ++i) bits = (bits << 1) | (s[i] == '1' ? 1 : 0);
    return bits;
}
static inline void pglyph(uint32_t* color, int W, int H, int x, int y, int code, uint32_t col, int size) {
    int bits = glyphBits(code);
    for (int n = 0; n < 15; ++n) {
        if ((bits >> (14 - n)) & 1) {
            pbox(color, W, H, x + (n % 3) * size, y + (n / 3) * size, size, size, col);
        }
    }
}
static inline int ptextWidth(int count, int size = 1) { return (count * 4 - 1) * size; }
static inline void ptext(uint32_t* color, int W, int H, int x, int y, const char* word, uint32_t col, int size = 1) {
    for (int i = 0; word[i]; ++i) pglyph(color, W, H, x + i * 4 * size, y, (unsigned char)word[i], col, size);
}
static inline void pnumber(uint32_t* color, int W, int H, int x, int y, int value, int digits, uint32_t col, int size = 1) {
    int rest = value > 0 ? value : 0;
    for (int i = digits - 1; i >= 0; --i) {
        pglyph(color, W, H, x + i * 4 * size, y, '0' + (rest % 10), col, size);
        rest /= 10;
    }
}
