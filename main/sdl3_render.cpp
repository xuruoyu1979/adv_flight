// Software renderer for the SDL3 compatibility layer.
#include "sdl3_internal.h"
#include "platform.h"
#include "stb_image.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#include <vector>

#ifdef ESP_PLATFORM
#include <esp_heap_caps.h>
#endif

// ---------------------------------------------------------------------------
// Textures
// ---------------------------------------------------------------------------
KyTexture* tex_create(int logical_w, int logical_h, bool is_target)
{
    if (logical_w <= 0 || logical_h <= 0) return nullptr;
    auto* t = new KyTexture();
    t->format = SDL_PIXELFORMAT_RGBA8888; t->refcount = 1;
    t->w = logical_w;
    t->h = logical_h;
    t->pw = std::max(1, (int)std::lround(logical_w * g_scale));
    t->ph = std::max(1, (int)std::lround(logical_h * g_scale));
    size_t npix = (size_t)t->pw * t->ph;
    t->rgb = (uint8_t*)std::malloc(npix);
    if (t->rgb) std::memset(t->rgb, 0, npix);
    t->has_alpha = false;
    t->is_target = is_target;
    if (!t->rgb) {
        extern uint32_t platform_free_heap(void); extern uint32_t platform_largest_free(void);
        size_t pt = 0, pl = 0; kys_pool_info(&pt, &pl);
        printf("[kys] tex_create %dx%d (%dx%d) alloc FAIL free=%u largest=%u pool_largest=%u\n", logical_w, logical_h, t->pw, t->ph, (unsigned)platform_free_heap(), (unsigned)platform_largest_free(), (unsigned)pl);
        delete t; return nullptr;
    }
    return t;
}

void tex_free(KyTexture* t)
{
    if (!t) return;
    // single allocation: rgb + (1-bit alpha plane placed after rgb)
    if (!t->is_flash) std::free(t->rgb);
    delete t;
}

SDL_Texture* SDL_CreateTexture(SDL_Renderer* renderer, SDL_PixelFormat format,
                               SDL_TextureAccess access, int w, int h)
{
    (void)renderer; (void)format;
    KyTexture* t = tex_create(w, h, access == SDL_TEXTUREACCESS_TARGET);
    if (t && access == SDL_TEXTUREACCESS_TARGET && w == g_window.w && h == g_window.h) {
        g_main_target = t;   // the window-sized render target doubles as the screen
    }
    return (SDL_Texture*)t;
}

void SDL_DestroyTexture(SDL_Texture* texture)
{
    if (texture == (SDL_Texture*)g_main_target) g_main_target = nullptr;
    tex_free(KTX(texture));
}

bool SDL_GetTextureSize(SDL_Texture* texture, float* w, float* h)
{
    if (!texture) { if (w) *w = 0; if (h) *h = 0; return false; }
    if (w) *w = (float)texture->w;
    if (h) *h = (float)texture->h;
    return true;
}

bool SDL_SetTextureBlendMode(SDL_Texture* t, SDL_BlendMode mode) { if (t) KTX(t)->blend = mode; return true; }
bool SDL_GetTextureBlendMode(SDL_Texture* t, SDL_BlendMode* mode) { if (t && mode) *mode = KTX(t)->blend; return true; }
bool SDL_SetTextureColorMod(SDL_Texture* t, Uint8 r, Uint8 g, Uint8 b) { if (t) { KTX(t)->rmod = r; KTX(t)->gmod = g; KTX(t)->bmod = b; } return true; }
bool SDL_SetTextureAlphaMod(SDL_Texture* t, Uint8 a) { if (t) KTX(t)->amod = a; return true; }
bool SDL_SetTextureColorModFloat(SDL_Texture* t, float r, float g, float b)
{ return SDL_SetTextureColorMod(t, (Uint8)(r * 255), (Uint8)(g * 255), (Uint8)(b * 255)); }
bool SDL_SetTextureAlphaModFloat(SDL_Texture* t, float a) { return SDL_SetTextureAlphaMod(t, (Uint8)(a * 255)); }
bool SDL_SetTextureScaleMode(SDL_Texture* t, SDL_ScaleMode m) { (void)t; (void)m; return true; }
bool SDL_SetDefaultTextureScaleMode(SDL_Renderer* r, SDL_ScaleMode m) { (void)r; (void)m; return true; }

SDL_PropertiesID SDL_GetTextureProperties(SDL_Texture* t) { (void)t; return 1; }
SDL_PropertiesID SDL_GetRendererProperties(SDL_Renderer* r) { (void)r; return 1; }
const char* SDL_GetRendererName(SDL_Renderer* r) { (void)r; return "software"; }

// ---------------------------------------------------------------------------
// Surfaces (RGBA8888: r,g,b,a byte order in memory)
// ---------------------------------------------------------------------------
SDL_Surface* SDL_CreateSurface(int w, int h, SDL_PixelFormat format)
{
    if (w <= 0 || h <= 0) return nullptr;
    auto* s = new SDL_Surface();
    s->w = w; s->h = h; s->format = format; s->pitch = w * 4;
    s->pixels = std::calloc((size_t)w * h, 4);
    s->refcount = 1;
    if (!s->pixels) { delete s; return nullptr; }
    return s;
}
void SDL_DestroySurface(SDL_Surface* s) { if (s) { std::free(s->pixels); delete s; } }

bool SDL_FillSurfaceRect(SDL_Surface* s, const SDL_Rect* rect, Uint32 color)
{
    if (!s) return false;
    int x0 = 0, y0 = 0, x1 = s->w, y1 = s->h;
    if (rect) { x0 = rect->x; y0 = rect->y; x1 = x0 + rect->w; y1 = y0 + rect->h; }
    if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0; if (x1 > s->w) x1 = s->w; if (y1 > s->h) y1 = s->h;
    uint8_t* p = (uint8_t*)s->pixels;
    // SDL_PIXELFORMAT_RGBA8888 stored as 32-bit: R=byte3, G=byte2, B=byte1, A=byte0
    Uint8 r = (color >> 24) & 255, g = (color >> 16) & 255, b = (color >> 8) & 255, a = color & 255;
    for (int y = y0; y < y1; y++) {
        uint8_t* q = p + (size_t)y * s->pitch + x0 * 4;
        for (int x = x0; x < x1; x++, q += 4) { q[0] = a; q[1] = b; q[2] = g; q[3] = r; }
    }
    return true;
}

bool SDL_ReadSurfacePixel(SDL_Surface* s, int x, int y, Uint8* r, Uint8* g, Uint8* b, Uint8* a)
{
    if (!s || !s->pixels || x < 0 || y < 0 || x >= s->w || y >= s->h) return false;
    uint8_t* q = (uint8_t*)s->pixels + (size_t)y * s->pitch + x * 4;
    if (r) *r = q[3]; if (g) *g = q[2]; if (b) *b = q[1]; if (a) *a = q[0];
    return true;
}
bool SDL_WriteSurfacePixel(SDL_Surface* s, int x, int y, Uint8 r, Uint8 g, Uint8 b, Uint8 a)
{
    if (!s || !s->pixels || x < 0 || y < 0 || x >= s->w || y >= s->h) return false;
    uint8_t* q = (uint8_t*)s->pixels + (size_t)y * s->pitch + x * 4;
    q[0] = a; q[1] = b; q[2] = g; q[3] = r;
    return true;
}

SDL_Surface* SDL_ConvertSurface(SDL_Surface* s, SDL_PixelFormat format)
{
    (void)format;
    if (!s) return nullptr;
    SDL_Surface* n = SDL_CreateSurface(s->w, s->h, s->format);
    if (n) { std::memcpy(n->pixels, s->pixels, (size_t)s->w * s->h * 4); }
    return n;
}

// Build a texture from an RGBA8888(-layout LE: [a,b,g,r]) surface, downscaling
// to the panel scale with box averaging. If surface->scale > 1 the surface
// holds a high-res glyph image that gets reduced to `w x h` logical * scale.
SDL_Texture* SDL_CreateTextureFromSurface(SDL_Renderer* renderer, SDL_Surface* s)
{
    (void)renderer;
    if (!s || s->w <= 0 || s->h <= 0) return nullptr;
    if (g_img2_rgb) {
        // KYSIMG2 payload: move the RGB565(+alpha) planes straight into the texture
        KyTexture* t = new KyTexture();
        t->format = SDL_PIXELFORMAT_RGBA8888; t->refcount = 1;
        t->w = s->w; t->h = s->h;
        t->pw = g_img_pw > 0 ? g_img_pw : (int)std::lround(s->w * g_scale);
        t->ph = g_img_ph > 0 ? g_img_ph : (int)std::lround(s->h * g_scale);
        t->rgb = (uint8_t*)g_img2_rgb;
        t->a = (uint8_t*)g_img2_a;
        t->has_alpha = g_img2_has_a != 0;
        g_img2_rgb = nullptr; g_img2_a = nullptr; g_img2_has_a = 0; g_img_pw = g_img_ph = 0;
        return (SDL_Texture*)t;
    }
    if (!s->pixels) return nullptr;
    KyTexture* t = tex_create(s->w, s->h, false);
    if (!t) return nullptr;
    const int pw = t->pw, ph = t->ph;
    uint8_t* src = (uint8_t*)s->pixels;
    const int sw = s->w, sh = s->h, spitch = s->pitch;
    bool any_alpha = false;
    for (int y = 0; y < sh && !any_alpha; y++) {
        uint8_t* row = src + (size_t)y * spitch;
        for (int x = 0; x < sw; x++) { if (row[x * 4] != 255) { any_alpha = true; break; } }
    }
    if (any_alpha) {
        // convert the rgb block to a single rgb + 1-bit alpha block
        size_t n = (size_t)pw * ph, asz = (n + 7) / 8;
        uint8_t* nb = (uint8_t*)std::malloc(n + asz);
        if (!nb) { tex_free(t); return nullptr; }
        std::memcpy(nb, t->rgb, n);
        std::memset(nb + n, 0, asz);
        std::free(t->rgb);
        t->rgb = nb;
        t->a = nb + n;
        t->has_alpha = true;
    }
    for (int dy = 0; dy < ph; dy++) {
        int sy0 = (int)((int64_t)dy * sh / ph);
        int sy1 = (int)((int64_t)(dy + 1) * sh / ph);
        if (sy1 <= sy0) sy1 = sy0 + 1;
        if (sy1 > sh) sy1 = sh;
        for (int dx = 0; dx < pw; dx++) {
            int sx0 = (int)((int64_t)dx * sw / pw);
            int sx1 = (int)((int64_t)(dx + 1) * sw / pw);
            if (sx1 <= sx0) sx1 = sx0 + 1;
            if (sx1 > sw) sx1 = sw;
            int sr = 0, sg = 0, sb = 0, sa = 0, n = 0;
            for (int y = sy0; y < sy1; y++) {
                uint8_t* row = src + (size_t)y * spitch;
                for (int x = sx0; x < sx1; x++) {
                    sb += row[x * 4 + 1]; sg += row[x * 4 + 2]; sr += row[x * 4 + 3]; sa += row[x * 4 + 0];
                    n++;
                }
            }
            if (n == 0) n = 1;
            t->rgb[(size_t)dy * pw + dx] = rgb565(sr / n, sg / n, sb / n);
            if (t->a && sa / n >= 128) t->a[((size_t)dy * pw + dx) >> 3] |= (uint8_t)(1u << (((size_t)dy * pw + dx) & 7));
        }
    }
    return (SDL_Texture*)t;
}

bool SDL_UpdateTexture(SDL_Texture* t, const SDL_Rect* rect, const void* pixels, int pitch)
{
    (void)rect; (void)pixels; (void)pitch; (void)t;
    return true;
}
bool SDL_UpdateYUVTexture(SDL_Texture* t, const SDL_Rect* rect,
                          const Uint8* Y, int pitchY, const Uint8* U, int pitchU,
                          const Uint8* V, int pitchV)
{
    (void)t; (void)rect; (void)Y; (void)pitchY; (void)U; (void)pitchU; (void)V; (void)pitchV;
    return true;
}
bool SDL_LockTexture(SDL_Texture* t, const SDL_Rect* rect, void** pixels, int* pitch)
{
    if (!t) return false;
    if (pixels) *pixels = KTX(t)->rgb;
    if (pitch) *pitch = KTX(t)->pw * 2;
    return true;
}
void SDL_UnlockTexture(SDL_Texture* t) { (void)t; }

// ---------------------------------------------------------------------------
// Renderer
// ---------------------------------------------------------------------------
SDL_Renderer* SDL_GetRenderer(SDL_Window* window) { (void)window; return (SDL_Renderer*)&g_renderer; }
SDL_Renderer* SDL_CreateRendererWithProperties(SDL_PropertiesID props) { (void)props; return (SDL_Renderer*)&g_renderer; }
void SDL_DestroyRenderer(SDL_Renderer* r) { (void)r; }

SDL_Texture* SDL_GetRenderTarget(SDL_Renderer* r) { return r ? (SDL_Texture*)KRN(r)->target : nullptr; }
bool SDL_SetRenderTarget(SDL_Renderer* r, SDL_Texture* t) { if (r) KRN(r)->target = KTX(t); return true; }
bool SDL_GetCurrentRenderOutputSize(SDL_Renderer* r, int* w, int* h)
{
    if (r && KRN(r)->target) { if (w) *w = KRN(r)->target->w; if (h) *h = KRN(r)->target->h; }
    else { if (w) *w = g_window.w; if (h) *h = g_window.h; }
    return true;
}
bool SDL_SetRenderDrawColor(SDL_Renderer* r, Uint8 cr, Uint8 cg, Uint8 cb, Uint8 ca)
{ if (r) { KRN(r)->dr = cr; KRN(r)->dg = cg; KRN(r)->db = cb; KRN(r)->da = ca; } return true; }
bool SDL_SetRenderDrawBlendMode(SDL_Renderer* r, SDL_BlendMode m) { if (r) KRN(r)->draw_blend = m; return true; }
bool SDL_RenderClear(SDL_Renderer* r) { (void)r; return true; }
bool SDL_RenderPresent(SDL_Renderer* r) { (void)r; renderer_present(); return true; }

bool SDL_RenderFillRect(SDL_Renderer* r, const SDL_FRect* rect)
{
    if (!r) return false;
    float x = 0, y = 0, w = g_window.w, h = g_window.h;
    if (rect) { x = rect->x; y = rect->y; w = rect->w; h = rect->h; }
    renderer_fill_rect_color(x, y, w, h, KRN(r)->dr, KRN(r)->dg, KRN(r)->db, KRN(r)->da, KRN(r)->draw_blend);
    return true;
}
bool SDL_RenderRect(SDL_Renderer* r, const SDL_FRect* rect) { (void)r; (void)rect; return true; }

SDL_Surface* SDL_RenderReadPixels(SDL_Renderer* r, const SDL_Rect* rect)
{
    (void)r;
    int w = rect ? rect->w : g_window.w, h = rect ? rect->h : g_window.h;
    SDL_Surface* s = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_RGBA8888);
    if (!s) return nullptr;
    // copy from backbuffer (scaled)
    uint8_t* dst = (uint8_t*)s->pixels;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            int sx = (int)(x * g_scale), sy = (int)(y * g_scale);
            if (!g_main_target || !g_main_target->rgb) continue;
            if (sx < 0) sx = 0; if (sy < 0) sy = 0;
            if (sx >= g_main_target->pw) sx = g_main_target->pw - 1; if (sy >= g_main_target->ph) sy = g_main_target->ph - 1;
            int rr, gg, bb; unpack565(g_main_target->rgb[sy * g_main_target->pw + sx], rr, gg, bb);
            uint8_t* q = dst + (size_t)y * s->pitch + x * 4;
            q[0] = 255; q[1] = bb; q[2] = gg; q[3] = rr;
        }
    }
    return s;
}
