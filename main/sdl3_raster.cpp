// Software rasterizer for quads, rect fills and the SDL_RenderGeometry API.
#include "sdl3_internal.h"
#include "platform.h"

#include <algorithm>
#include <cmath>
#include <cstring>

// Target pixel buffer accessor
struct TargetView
{
    uint8_t* rgb;   // 8-bit palette index
    uint8_t* a;     // optional alpha plane (only targets have null)
    int w, h;
};

static TargetView get_target(KyTexture* t)
{
    if (t) return { t->rgb, t->a, t->pw, t->ph };
    if (g_main_target) return { g_main_target->rgb, g_main_target->a, g_main_target->pw, g_main_target->ph };
    return { nullptr, nullptr, 0, 0 };
}

// adv_kys: fast 1:1 blit for the scene hot path (palette-indexed textures,
// no colour mod, no scaling, no rotation), modelled on PAL's direct
// framebuffer blit: row memcpy for opaque rows, coalesced opaque runs for
// 1-bit alpha rows.  Returns false when the general path is needed.
static bool blit_tile_1to1(TargetView& tv, KyTexture* src, int dx0, int dy0, float cr, float cg, float cb, float ca)
{
    if (!src || !src->rgb || !src->has_alpha) return false;
    if (cr < 0.999f || cg < 0.999f || cb < 0.999f || ca < 0.999f) return false;
    if (src->rmod != 255 || src->gmod != 255 || src->bmod != 255 || src->amod != 255) return false;
    if (src->blend != SDL_BLENDMODE_BLEND && src->blend != SDL_BLENDMODE_NONE) return false;
    const int sw = src->pw, sh = src->ph;
    const int x0 = dx0 < 0 ? 0 : dx0, y0 = dy0 < 0 ? 0 : dy0;
    const int x1 = dx0 + sw > tv.w ? tv.w : dx0 + sw, y1 = dy0 + sh > tv.h ? tv.h : dy0 + sh;
    if (x1 <= x0 || y1 <= y0) return true;
    const bool has_a = src->has_alpha && src->a;
    for (int y = y0; y < y1; y++) {
        const int sy = y - dy0;
        const uint8_t* s = src->rgb + (size_t)sy * sw + (x0 - dx0);
        uint8_t* d = tv.rgb + (size_t)y * tv.w + x0;
        const int w = x1 - x0;
        if (!has_a) { std::memcpy(d, s, (size_t)w); continue; }
        const size_t arow = (size_t)sy * sw;
        const int ax = x0 - dx0;
        int pos = 0;
        while (pos < w) {
            while (pos < w && !tex_alpha(src->a, arow + ax + pos)) pos++;
            int start = pos;
            while (pos < w && tex_alpha(src->a, arow + ax + pos)) pos++;
            if (pos > start) std::memcpy(d + start, s + start, (size_t)(pos - start));
        }
    }
    return true;
}

static inline void blend_pixel(uint8_t* dst, int r, int g, int b, int sa, uint32_t blend)
{
    if (sa <= 0) return;
    if (blend == SDL_BLENDMODE_NONE || sa >= 255) {
        *dst = rgb565(r, g, b);
        return;
    }
    int dr, dg, db; unpack565(*dst, dr, dg, db);
    int nr, ng, nb;
    if (blend == SDL_BLENDMODE_ADD) {
        nr = dr + r * sa / 255; ng = dg + g * sa / 255; nb = db + b * sa / 255;
        if (nr > 255) nr = 255; if (ng > 255) ng = 255; if (nb > 255) nb = 255;
    } else {
        nr = (r * sa + dr * (255 - sa)) / 255;
        ng = (g * sa + dg * (255 - sa)) / 255;
        nb = (b * sa + db * (255 - sa)) / 255;
    }
    *dst = rgb565(nr, ng, nb);
}

// Axis-aligned scaled blit (fast path). dst rect in pixels, src rect in texture pixels.
void blit_scaled(const TargetView& tv, KyTexture* src,
                        int dx0, int dy0, int dw, int dh,
                        float sx0, float sy0, float sx1, float sy1,
                        float cr, float cg, float cb, float ca, uint32_t blend)
{
    if (!src || !src->rgb) return;
    if (dw <= 0 || dh <= 0) return;
    // adv_kys: 1:1 unrotated tile blit fast path (see blit_tile_1to1)
    if (dw == src->pw && dh == src->ph && (int)sx0 == 0 && (int)sy0 == 0 && (int)sx1 == dw && (int)sy1 == dh) {
        if (blit_tile_1to1(const_cast<TargetView&>(tv), src, dx0, dy0, cr, cg, cb, ca)) return;
    }
    int x0 = dx0 < 0 ? 0 : dx0, y0 = dy0 < 0 ? 0 : dy0;
    int x1 = dx0 + dw > tv.w ? tv.w : dx0 + dw, y1 = dy0 + dh > tv.h ? tv.h : dy0 + dh;
    if (x1 <= x0 || y1 <= y0) return;
    const int sw = src->pw, sh = src->ph;
    const bool sa = src->has_alpha && src->a;
    // cr..ca are normalised (0..1) vertex colour factors; combine with texture mods
    const float tr = cr * (src->rmod / 255.0f), tg = cg * (src->gmod / 255.0f), tb = cb * (src->bmod / 255.0f);
    const float ta = ca * (src->amod / 255.0f);
    // adv_kys: fast path for an unrotated "natural size" blit that is off by
    // 1 px (rounding of the pre-scaled texture size): integer copy with the
    // same nearest-neighbour mapping, no float per pixel.
    const int dwi = dw, dhi = dh;
    const bool natural = (dw <= (float)sw + 1.0f && dh <= (float)sh + 1.0f) &&
        ((sx0 == 0 && sy0 == 0) || (sx1 - sx0 == dw && sy1 - sy0 == dh));
    if (dw == (float)dwi && dh == (float)dhi && natural) {
        const bool full = (sx0 == 0 && sy0 == 0);
        const bool sa_n = sa, ident = (tr > 0.999f && tg > 0.999f && tb > 0.999f && ta > 0.999f);
        for (int y = y0; y < y1; y++) {
            int sy = full ? (y - dy0) * sh / dhi : (int)((sy0 + (y - dy0 + 0.5f) * (sy1 - sy0) / dh));
            if (sy < 0) sy = 0; if (sy >= sh) sy = sh - 1;
            const uint8_t* srow = src->rgb + (size_t)sy * sw;
            uint8_t* drow = tv.rgb + (size_t)y * tv.w;
            for (int x = x0; x < x1; x++) {
                int sxi = full ? (x - dx0) * sw / dwi : (int)((sx0 + (x - dx0 + 0.5f) * (sx1 - sx0) / dw));
                if (sxi < 0) sxi = 0; if (sxi >= sw) sxi = sw - 1;
                if (sa_n && !tex_alpha(src->a, (size_t)sy * sw + sxi)) continue;
                uint8_t c = srow[sxi];
                if (ident) { drow[x] = c; continue; }
                int r, g, b; unpack565(c, r, g, b);
                r = (int)(r * tr); g = (int)(g * tg); b = (int)(b * tb);
                blend_pixel(drow + x, r, g, b, (int)(255 * ta), blend);
            }
        }
        return;
    }
    const float u0 = sx0, v0 = sy0, dus = (sx1 - sx0) / dw, dvs = (sy1 - sy0) / dh;
    for (int y = y0; y < y1; y++) {
        float v = v0 + (y - dy0 + 0.5f) * dvs;
        int sy = (int)v; if (sy < 0) sy = 0; if (sy >= sh) sy = sh - 1;
        const uint8_t* srow = src->rgb + (size_t)sy * sw;
        uint8_t* drow = tv.rgb + (size_t)y * tv.w;
        for (int x = x0; x < x1; x++) {
            float u = u0 + (x - dx0 + 0.5f) * dus;
            int sxi = (int)u; if (sxi < 0) sxi = 0; if (sxi >= sw) sxi = sw - 1;
            int r, g, b; unpack565(srow[sxi], r, g, b);
            int al = 255;
            if (sa && !tex_alpha(src->a, (size_t)sy * sw + sxi)) continue;
            r = (int)(r * tr); g = (int)(g * tg); b = (int)(b * tb);
            int af = (int)(al * ta);
            blend_pixel(drow + x, r, g, b, af, blend);
        }
    }
}

static inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

// Scaled blit with per-vertex (bilinear) colour factors, matching the SDL
// vertex-colour semantics used by Engine::renderTextureLight. dst rect in
// pixels, src rect in texture pixels. Falls back to flat blit when colours
// are uniform (callers use blit_scaled directly for that).
static void blit_scaled_light(const TargetView& tv, KyTexture* src,
                       int dx0, int dy0, int dw, int dh,
                       float sx0, float sy0, float sx1, float sy1,
                       const float col[4][4], uint32_t blend)
{
    if (!src || !src->rgb) return;
    if (dw <= 0 || dh <= 0) return;
    int x0 = dx0 < 0 ? 0 : dx0, y0 = dy0 < 0 ? 0 : dy0;
    int x1 = dx0 + dw > tv.w ? tv.w : dx0 + dw, y1 = dy0 + dh > tv.h ? tv.h : dy0 + dh;
    if (x1 <= x0 || y1 <= y0) return;
    const int sw = src->pw, sh = src->ph;
    const float dus = (sx1 - sx0) / dw, dvs = (sy1 - sy0) / dh;
    const bool sa = src->has_alpha && src->a;
    const float tr = src->rmod / 255.0f, tg = src->gmod / 255.0f, tb = src->bmod / 255.0f, ta = src->amod / 255.0f;
    const bool blend_on = blend != SDL_BLENDMODE_NONE;
    for (int y = y0; y < y1; y++) {
        float fy = (y - dy0 + 0.5f) / dh;
        float v = sy0 + (y - dy0 + 0.5f) * dvs;
        int sy = (int)v; if (sy < 0) sy = 0; if (sy >= sh) sy = sh - 1;
        const uint8_t* srow = src->rgb + (size_t)sy * sw;
        uint8_t* drow = tv.rgb + (size_t)y * tv.w;
        // top/bottom colour interpolation along y
        for (int x = x0; x < x1; x++) {
            float fx = (x - dx0 + 0.5f) / dw;
            float u = sx0 + (x - dx0 + 0.5f) * dus;
            int sxi = (int)u; if (sxi < 0) sxi = 0; if (sxi >= sw) sxi = sw - 1;
            if (sa && !tex_alpha(src->a, (size_t)sy * sw + sxi)) continue;
            int r, g, b; unpack565(srow[sxi], r, g, b);
            int al = 255;
            float w00 = (1 - fx) * (1 - fy), w10 = fx * (1 - fy), w01 = (1 - fx) * fy, w11 = fx * fy;
            float cr = col[0][0] * w00 + col[1][0] * w10 + col[2][0] * w01 + col[3][0] * w11;
            float cg = col[0][1] * w00 + col[1][1] * w10 + col[2][1] * w01 + col[3][1] * w11;
            float cb = col[0][2] * w00 + col[1][2] * w10 + col[2][2] * w01 + col[3][2] * w11;
            float ca = col[0][3] * w00 + col[1][3] * w10 + col[2][3] * w01 + col[3][3] * w11;
            int rr = (int)(r * cr * tr);
            int gg = (int)(g * cg * tg);
            int bb = (int)(b * cb * tb);
            int af = (int)(al * ca * ta);
            if (blend_on) blend_pixel(drow + x, rr, gg, bb, af, blend);
            else drow[x] = (af > 0) ? rgb565(rr, gg, bb) : drow[x];
        }
    }
}

void blit_scaled_light_tv(KyTexture* src, int dx0, int dy0, int dw, int dh,
                          float sx0, float sy0, float sx1, float sy1,
                          const float col[4][4], uint32_t blend)
{
    TargetView tv = get_target(g_renderer.target);
    if (!tv.rgb) return;
    blit_scaled_light(tv, src, dx0, dy0, dw, dh, sx0, sy0, sx1, sy1, col, blend);
}

// Generic textured triangle: p[3] pixel coords, uv[3] normalized, col[3][4] (r,g,b,a 0..1)
void raster_tri(const TargetView& tv, KyTexture* src,
                       const float p[3][2], const float uv[3][2], const float col[3][4],
                       uint32_t blend, float tr, float tg, float tb, float ta)
{
    float minx = std::min(p[0][0], std::min(p[1][0], p[2][0]));
    float maxx = std::max(p[0][0], std::max(p[1][0], p[2][0]));
    float miny = std::min(p[0][1], std::min(p[1][1], p[2][1]));
    float maxy = std::max(p[0][1], std::max(p[1][1], p[2][1]));
    int x0 = std::max(0, (int)std::floor(minx));
    int y0 = std::max(0, (int)std::floor(miny));
    int x1 = std::min(tv.w, (int)std::ceil(maxx) + 1);
    int y1 = std::min(tv.h, (int)std::ceil(maxy) + 1);
    if (x1 <= x0 || y1 <= y0) return;
    float area = (p[1][0] - p[0][0]) * (p[2][1] - p[0][1]) - (p[2][0] - p[0][0]) * (p[1][1] - p[0][1]);
    if (std::fabs(area) < 1e-6f) return;
    float inv = 1.0f / area;
    const int sw = src ? src->pw : 0, sh = src ? src->ph : 0;
    const bool has_a = src && src->has_alpha && src->a;
    for (int y = y0; y < y1; y++) {
        float py = y + 0.5f;
        uint8_t* drow = tv.rgb + (size_t)y * tv.w;
        for (int x = x0; x < x1; x++) {
            float px = x + 0.5f;
            float w0 = ((p[1][0] - px) * (p[2][1] - py) - (p[2][0] - px) * (p[1][1] - py)) * inv;
            float w1 = ((p[2][0] - px) * (p[0][1] - py) - (p[0][0] - px) * (p[2][1] - py)) * inv;
            float w2 = 1.0f - w0 - w1;
            if (w0 < -0.0005f || w1 < -0.0005f || w2 < -0.0005f) continue;
            float vc[4];
            for (int k = 0; k < 4; k++)
                vc[k] = w0 * col[0][k] + w1 * col[1][k] + w2 * col[2][k];
            int sr = 255, sg = 255, sb = 255, sa = 255;
            if (src && src->rgb) {
                float u = (w0 * uv[0][0] + w1 * uv[1][0] + w2 * uv[2][0]) * sw - 0.5f;
                float v = (w0 * uv[0][1] + w1 * uv[1][1] + w2 * uv[2][1]) * sh - 0.5f;
                int iu = (int)std::floor(u), iv = (int)std::floor(v);
                float fu = u - iu, fv = v - iv;
                int r0 = 0, g0 = 0, b0 = 0, r1 = 0, g1 = 0, b1 = 0, r2 = 0, g2 = 0, b2 = 0, r3 = 0, g3 = 0, b3 = 0;
                int a0 = 255, a1 = 255, a2 = 255, a3 = 255;
                int xs[2] = { iu, iu + 1 }, ys[2] = { iv, iv + 1 };
                for (int j = 0; j < 2; j++) {
                    int yy = ys[j] < 0 ? 0 : (ys[j] >= sh ? sh - 1 : ys[j]);
                    for (int i = 0; i < 2; i++) {
                        int xx = xs[i] < 0 ? 0 : (xs[i] >= sw ? sw - 1 : xs[i]);
                        int rr, gg, bb; unpack565(src->rgb[(size_t)yy * sw + xx], rr, gg, bb);
                        int al = has_a ? tex_alpha(src->a, (size_t)yy * sw + xx) * 255 : 255;
                        if (j == 0 && i == 0) { r0 = rr; g0 = gg; b0 = bb; a0 = al; }
                        else if (j == 0) { r1 = rr; g1 = gg; b1 = bb; a1 = al; }
                        else if (i == 0) { r2 = rr; g2 = gg; b2 = bb; a2 = al; }
                        else { r3 = rr; g3 = gg; b3 = bb; a3 = al; }
                    }
                }
                float w00 = (1 - fu) * (1 - fv), w10 = fu * (1 - fv), w01 = (1 - fu) * fv, w11 = fu * fv;
                sr = (int)(r0 * w00 + r1 * w10 + r2 * w01 + r3 * w11);
                sg = (int)(g0 * w00 + g1 * w10 + g2 * w01 + g3 * w11);
                sb = (int)(b0 * w00 + b1 * w10 + b2 * w01 + b3 * w11);
                sa = (int)(a0 * w00 + a1 * w10 + a2 * w01 + a3 * w11);
            }
            sr = (int)(sr * vc[0] * tr * 255.0f);
            sg = (int)(sg * vc[1] * tg * 255.0f);
            sb = (int)(sb * vc[2] * tb * 255.0f);
            int alpha = (int)(sa * vc[3] * ta);
            if (alpha > 255) alpha = 255;
            blend_pixel(drow + x, sr, sg, sb, alpha, blend);
        }
    }
}

void renderer_draw_quad(KyTexture* tex, const float dst[4][2], const float uv[4][2],
                        const float col[4][4], uint32_t blend, bool,
                        float tr, float tg, float tb, float ta)
{
    TargetView tv = get_target(g_renderer.target);
    float p[4][2];
    for (int i = 0; i < 4; i++) { p[i][0] = dst[i][0] * g_scale; p[i][1] = dst[i][1] * g_scale; }
    const int idx[6] = { 0, 1, 2, 2, 3, 0 };
    for (int k = 0; k < 6; k += 3) {
        float tp[3][2], tuv[3][2], tc[3][4];
        for (int j = 0; j < 3; j++) {
            int i = idx[k + j];
            tp[j][0] = p[i][0]; tp[j][1] = p[i][1];
            tuv[j][0] = uv[i][0]; tuv[j][1] = uv[i][1];
            for (int c = 0; c < 4; c++) tc[j][c] = col[i][c];
        }
        raster_tri(tv, tex, tp, tuv, tc, blend, tr, tg, tb, ta);
    }
}

void renderer_fill_rect_color(float x, float y, float w, float h, int r, int g, int b, int a, uint32_t blend)
{
    TargetView tv = get_target(g_renderer.target);
    if (!tv.rgb) return;
    int px0 = (int)std::lround(x * g_scale), py0 = (int)std::lround(y * g_scale);
    int px1 = (int)std::lround((x + w) * g_scale), py1 = (int)std::lround((y + h) * g_scale);
    if (px0 < 0) px0 = 0; if (py0 < 0) py0 = 0;
    if (px1 > tv.w) px1 = tv.w; if (py1 > tv.h) py1 = tv.h;
    for (int yy = py0; yy < py1; yy++) {
        uint8_t* row = tv.rgb + (size_t)yy * tv.w;
        for (int xx = px0; xx < px1; xx++) blend_pixel(row + xx, r, g, b, a, blend);
    }
}

void renderer_fill_rect(int x, int y, int w, int h, uint32_t blend)
{
    renderer_fill_rect_color((float)x, (float)y, (float)w, (float)h,
                             g_renderer.dr, g_renderer.dg, g_renderer.db, g_renderer.da, blend);
}

void renderer_present(void)
{
    if (!g_main_target || !g_main_target->rgb) return;
    platform_present(g_main_target->rgb, g_main_target->pw, g_main_target->ph);
}

void blit_scaled_tv(KyTexture* src, int dx0, int dy0, int dw, int dh,
                    float sx0, float sy0, float sx1, float sy1,
                    float cr, float cg, float cb, float ca, uint32_t blend)
{
    TargetView tv = get_target(g_renderer.target);
    if (!tv.rgb) return;
    blit_scaled(tv, src, dx0, dy0, dw, dh, sx0, sy0, sx1, sy1, cr, cg, cb, ca, blend);
}

void raster_tri_public(KyTexture* src, const float p[3][2], const float uv[3][2], const float col[3][4],
                       uint32_t blend, float tr, float tg, float tb, float ta)
{
    TargetView tv = get_target(g_renderer.target);
    if (!tv.rgb) return;
    raster_tri(tv, src, p, uv, col, blend, tr, tg, tb, ta);
}

// FONT10 glyph blit directly into the current render target (8-bit indexed).
extern "C" void kys_font10_blit(int px, int py, const uint8_t* bm, uint8_t color, uint8_t alpha)
{
    if (!bm) return;
    TargetView tv = get_target(g_renderer.target);
    if (!tv.rgb) return;
    for (int gy = 0; gy < 10; gy++)
    {
        int y = py + gy;
        if (y < 0 || y >= tv.h) continue;
        for (int gx = 0; gx < 10; gx++)
        {
            int x = px + gx;
            if (x < 0 || x >= tv.w) continue;
            int bit = gy * 10 + gx;
            if (!(bm[bit >> 3] & (0x80 >> (bit & 7)))) continue;
            if (alpha >= 250) { tv.rgb[(size_t)y * tv.w + x] = color; }
            else
            {
                int dr, dg, db; unpack565(tv.rgb[(size_t)y * tv.w + x], dr, dg, db);
                int sr, sg, sb; unpack565(color, sr, sg, sb);
                tv.rgb[(size_t)y * tv.w + x] = rgb565((sr * alpha + dr * (255 - alpha)) / 255,
                                                      (sg * alpha + dg * (255 - alpha)) / 255,
                                                      (sb * alpha + db * (255 - alpha)) / 255);
            }
        }
    }
}
