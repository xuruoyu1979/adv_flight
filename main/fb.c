#include "game.h"

#include <esp_heap_caps.h>
#include <esp_log.h>

void fb_alloc(Fb* fb, int max_w, int max_h) {
    size_t n = (size_t)max_w * max_h;
    fb->color = heap_caps_malloc(n * sizeof(uint32_t), MALLOC_CAP_INTERNAL);
    fb->depth = heap_caps_malloc(n * sizeof(int16_t), MALLOC_CAP_INTERNAL);
    fb->mask = heap_caps_malloc((n + 7) / 8, MALLOC_CAP_INTERNAL);
    if(!fb->color || !fb->depth || !fb->mask) {
        ESP_LOGE("FB", "alloc failed for %dx%d: %p %p %p", max_w, max_h, fb->color, fb->depth, fb->mask);
    }
    if(fb->mask) memset(fb->mask, 0, (n + 7) / 8);
    fb->width = 0;
    fb->height = 0;
}

void fb_set_size(Fb* fb, int w, int h) {
    fb->width = w;
    fb->height = h;
}

void fb_clear(Fb* fb) {
    size_t n = (size_t)fb->width * fb->height;
    memset(fb->color, 0, n * sizeof(uint32_t));
    for(size_t i = 0; i < n; i++) fb->depth[i] = FAR_DEPTH;
}

// ── camera

bool cam_project(Cam* cam, float x, float y, float z) {
    const float NEAR = 0.12f;
    float dx = x - cam->x;
    float dy = y - cam->y;
    float depth = dx * cam->sin_ - dy * cam->cos_;
    float den = 1 + cam->persp * depth;
    if(den < NEAR) return false;
    float scale = cam->zoom / den;
    cam->depth = depth;
    cam->scale = scale;
    cam->sx = cam->cx + scale * (dx * cam->cos_ + dy * cam->sin_);
    cam->sy = cam->cy - scale * (z - cam->alt + cam->tilt * depth);
    return true;
}

float cam_horizon_row(const Cam* cam) {
    return cam->persp > 1e-7f ? cam->cy - (cam->zoom * cam->tilt) / cam->persp : -1e9f;
}

float cam_eye_distance(const Cam* cam) {
    return cam->persp > 1e-7f ? cam->depth + 1.0f / cam->persp : 1e9f;
}

void cam_aim(Cam* cam, float chase, float cockpit, const Vec3* look, float heading, float tilt,
             int width, int height, const Tune* tune) {
    cam->x = look->x;
    cam->y = look->y;
    cam->alt = look->alt;
    cam->heading = heading;
    cam->sin_ = sinf(heading);
    cam->cos_ = cosf(heading);
    cam->persp = chase / tune->chaseDistance + cockpit / tune->cockpitLook;
    cam->tilt = tilt;
    float chaseZoom = (tune->chaseWidth * width) / tune->craftWidth;
    if(chaseZoom < 1) chaseZoom = 1;
    int mw = width > height ? width : height;
    float cockpitZoom = (tune->cockpitLens * (float)mw) / tune->cockpitLook;
    if(cockpitZoom < 1) cockpitZoom = 1;
    cam->zoom = expf(chase * logf(chaseZoom) + cockpit * logf(cockpitZoom));
    cam->cx = (float)(width >> 1);
    cam->cy = (float)js_round(height * (0.5f + 0.13f * chase - 0.12f * cockpit));
}

// ── paint helpers

void p_dot(Layer* to, int x, int y, uint32_t col) {
    if(x >= 0 && y >= 0 && x < to->width && y < to->height) to->color[y * to->width + x] = col;
}

void p_box(Layer* to, int x, int y, int w, int h, uint32_t col) {
    int x0 = x < 0 ? 0 : x;
    int y0 = y < 0 ? 0 : y;
    int x1 = x + w > to->width ? to->width : x + w;
    int y1 = y + h > to->height ? to->height : y + h;
    for(int row = y0; row < y1; row++) {
        for(int colx = x0; colx < x1; colx++) to->color[row * to->width + colx] = col;
    }
}

void p_line(Layer* to, float x0, float y0, float x1, float y1, uint32_t col) {
    float dx = fabsf(x1 - x0), dy = fabsf(y1 - y0);
    float mx = dx > dy ? dx : dy;
    int steps = (int)ceilf(mx);
    if(steps < 1) steps = 1;
    for(int i = 0; i <= steps; i++) {
        p_dot(to, js_round(x0 + ((x1 - x0) * i) / steps), js_round(y0 + ((y1 - y0) * i) / steps),
              col);
    }
}

void p_disc(Layer* to, int cx, int cy, float radius, uint32_t col) {
    int rr = (int)ceilf(radius);
    for(int dy = -rr; dy <= (int)radius; dy++) {
        for(int dx = -rr; dx <= (int)radius; dx++) {
            if((float)(dx * dx + dy * dy) <= radius * radius) p_dot(to, cx + dx, cy + dy, col);
        }
    }
}

static const char* SHAPES_CHARS = "0123456789ADEGHLNPSTW";
static const char* SHAPES_BITS[] = {
    "111101101101111", // 0
    "010110010010111", // 1
    "111001111100111", // 2
    "111001111001111", // 3
    "101101111001001", // 4
    "111100111001111", // 5
    "111100111101111", // 6
    "111001001001001", // 7
    "111101111101111", // 8
    "111101111001111", // 9
    "010101111101101", // A
    "110101101101110", // D
    "111100110100111", // E
    "011100101101011", // G
    "101101111101101", // H
    "100100100100111", // L
    "111101101101101", // N
    "110101110100100", // P
    "011100010001110", // S
    "111010010010010", // T
    "101101111111101", // W
};

static uint16_t glyph_bits(int code) {
    for(int i = 0; i < 21; i++) {
        if((int)SHAPES_CHARS[i] == code) {
            uint16_t v = 0;
            for(int k = 0; k < 15; k++) v = (uint16_t)((v << 1) | (SHAPES_BITS[i][k] == '1'));
            return v;
        }
    }
    return 0;
}

static void glyph(Layer* to, int x, int y, int code, uint32_t col, int size) {
    uint16_t bits = glyph_bits(code);
    for(int n = 0; n < 15; n++) {
        if((bits >> (14 - n)) & 1) {
            p_box(to, x + (n % 3) * size, y + (n / 3) * size, size, size, col);
        }
    }
}

void p_text(Layer* to, int x, int y, const char* word, uint32_t col, int size) {
    for(int i = 0; word[i]; i++) glyph(to, x + i * 4 * size, y, word[i], col, size);
}

void p_number(Layer* to, int x, int y, float value, int digits, uint32_t col, int size) {
    int rest = (int)lroundf(value);
    if(rest < 0) rest = 0;
    for(int i = digits - 1; i >= 0; i--) {
        glyph(to, x + i * 4 * size, y, '0' + (rest % 10), col, size);
        rest /= 10;
    }
}

// ── roll (sheet)

void sheet_alloc(Sheet* s, int frame_w, int frame_h, uint8_t* pool) {
    size_t maxPix = SHEET_MAX_PIX;
    s->fb.color = (uint32_t*)pool;
    s->fb.depth = (int16_t*)(pool + maxPix * 4);
    s->fb.mask = pool + maxPix * 6;
    s->fb.width = frame_w;
    s->fb.height = frame_h;
    memset(s->fb.mask, 0, (maxPix + 7) / 8);
    s->cx = 0;
    s->cy = 0;
}

void sheet_fit(Sheet* s, int width, int height, float cx, float cy, float angle) {
    float c = cosf(angle), sn = sinf(angle);
    float left = 0, right = 0, top = 0, bottom = 0;
    for(int corner = 0; corner < 4; corner++) {
        float x = (float)((corner & 1) ? width : 0) - cx;
        float y = (float)((corner & 2) ? height : 0) - cy;
        float u = x * c - y * sn;
        float v = x * sn + y * c;
        if(u < left) left = u;
        if(u > right) right = u;
        if(v < top) top = v;
        if(v > bottom) bottom = v;
    }
    s->cx = (int)ceilf(-left) + 1;
    s->cy = (int)ceilf(-top) + 1;
    s->fb.width = s->cx + (int)ceilf(right) + 1;
    s->fb.height = s->cy + (int)ceilf(bottom) + 1;
}

void paste_rolled(Fb* fb, const Sheet* sheet, float cx, float cy, float angle) {
    int W = fb->width, H = fb->height;
    uint32_t* out = fb->color;
    const uint32_t* from = sheet->fb.color;
    int stride = sheet->fb.width;
    float c = cosf(angle), sn = sinf(angle);
    int o = 0;
    for(int y = 0; y < H; y++) {
        float u = sheet->cx + 0.5f - cx * c - (y - cy) * sn;
        float v = sheet->cy + 0.5f - cx * sn + (y - cy) * c;
        for(int x = 0; x < W; x++, u += c, v += sn) {
            int ui = (int)u;
            int vi = (int)v;
            if(u < 0 && u != (float)ui) ui--;
            if(v < 0 && v != (float)vi) vi--;
            out[o++] = from[vi * stride + ui];
        }
    }
}
