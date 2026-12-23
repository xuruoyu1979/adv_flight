#pragma once
// Internal shared declarations between the sdl3_*.cpp compat translation units.
#include "SDL3/SDL.h"
#include <string>
#include <vector>

#define PANEL_W 240
#define PANEL_H 135

// SDL_Texture is a public struct in SDL3 (format, w, h, refcount); we extend it.
// 1-bit alpha helper: alpha plane is bit-packed (row-major, LSB first).
// a[i>>3] bit (i&7) set = opaque. Null alpha plane = fully opaque.
static inline int tex_alpha(const void* a, size_t i) { return a ? (((const uint8_t*)a)[i >> 3] >> (i & 7)) & 1 : 1; }

struct KyTexture : public SDL_Texture
{
    int pw = 0, ph = 0;      // pixel buffer size (downscaled)
    bool has_alpha = false;
    uint8_t* rgb = nullptr;  // 8-bit indexed (256-colour palette), pw*ph
    uint8_t* a = nullptr;    // 1-bit alpha plane ((pw*ph+7)/8 bytes) or nullptr
    uint32_t blend = SDL_BLENDMODE_BLEND;
    Uint8 rmod = 255, gmod = 255, bmod = 255, amod = 255;
    bool is_target = false;
    bool is_flash = false;   // adv_kys: rgb/a point into the const flash atlas (never free)
};

struct KyRenderer
{
    KyTexture* target = nullptr; // nullptr = backbuffer
    Uint8 dr = 255, dg = 255, db = 255, da = 255;
    Uint32 draw_blend = SDL_BLENDMODE_BLEND;
};

struct KyWindow
{
    int w = 1280, h = 720;
    std::string title;
    Uint32 flags = 0;
};

struct KyIOStream
{
    void* f = nullptr;
    size_t mem_pos = 0, mem_len = 0;
    const uint8_t* mem = nullptr;
    std::vector<uint8_t>* dyn = nullptr;
    bool is_dyn = false;
};

static inline KyTexture* KTX(SDL_Texture* t) { return t ? static_cast<KyTexture*>(t) : nullptr; }
static inline KyWindow* KWN(SDL_Window* w) { return (KyWindow*)w; }
static inline KyRenderer* KRN(SDL_Renderer* r) { return (KyRenderer*)r; }
static inline KyIOStream* KIO(SDL_IOStream* s) { return (KyIOStream*)s; }

extern KyWindow g_window;
extern KyRenderer g_renderer;
// The main render target also acts as the on-screen backbuffer (no separate
// framebuffer is kept). Set when SDL_CreateTexture() is called with a target
// texture matching the window size.
extern KyTexture* g_main_target;
extern float g_scale;
extern int g_img_pw, g_img_ph;
#ifdef __cplusplus
extern "C" {
#endif
void kys_pool_init(size_t bytes);
void* kys_alloc(size_t n);
void kys_free(void* p);
void kys_pool_info(size_t* total, size_t* largest);
#ifdef __cplusplus
}
#endif
// Pending KYSIMG2 payload (ownership transferred to texture in CreateTextureFromSurface)
extern void* g_img2_rgb;
extern void* g_img2_a;
extern int g_img2_has_a;
extern char g_error[256];

void set_error(const char* msg);
uint8_t rgb565(int r, int g, int b);
void unpack565(uint8_t c, int& r, int& g, int& b);
KyTexture* tex_create(int logical_w, int logical_h, bool is_target);
void tex_free(KyTexture* t);
void renderer_draw_quad(KyTexture* tex, const float dst[4][2], const float uv[4][2],
                        const float col[4][4], uint32_t blend, bool tint_enabled,
                        float tr, float tg, float tb, float ta);
void renderer_fill_rect(int x, int y, int w, int h, uint32_t blend);
void renderer_fill_rect_color(float x, float y, float w, float h, int r, int g, int b, int a, uint32_t blend);
void renderer_present(void);
bool draw_blit_1to1(struct SDL_Texture* ktx, float dx, float dy, float dw, float dh);
void blit_scaled_light_tv(KyTexture* src, int dx0, int dy0, int dw, int dh,
                          float sx0, float sy0, float sx1, float sy1,
                          const float col[4][4], uint32_t blend);
void blit_scaled_tv(KyTexture* src, int dx0, int dy0, int dw, int dh,
                    float sx0, float sy0, float sx1, float sy1,
                    float cr, float cg, float cb, float ca, uint32_t blend);
void raster_tri_public(KyTexture* src, const float p[3][2], const float uv[3][2], const float col[3][4],
                       uint32_t blend, float tr, float tg, float tb, float ta);
