// SDL_RenderTextureRotated / SDL_RenderGeometry / present for the compat layer.
#include "sdl3_internal.h"
#include "platform.h"

#include <algorithm>
#include <cmath>
#include <cstring>

bool SDL_RenderTextureRotated(SDL_Renderer* renderer, SDL_Texture* texture,
                              const SDL_FRect* srcrect, const SDL_FRect* dstrect,
                              double angle, const SDL_FPoint* center, SDL_FlipMode flip)
{
    (void)renderer; (void)flip;
    KyTexture* kt = KTX(texture);
    if (!kt || !kt->rgb) return false;
    float dx = 0, dy = 0, dw = (float)g_window.w, dh = (float)g_window.h;
    if (dstrect) { dx = dstrect->x; dy = dstrect->y; dw = dstrect->w; dh = dstrect->h; }
    // Fast path: unscaled, unrotated 1:1 blit with the whole texture.
    // adv_kys: KYSIMG2 textures are pre-scaled (0.75 world / 0.1875 UI), so a
    // "natural size" blit (dstrect.w/h == the texture's logical size) covers
    // the whole pixel buffer 1:1; match tolerance is +/-1 px (rounding).
    if (angle == 0.0 && !srcrect && dw > 0 && dh > 0) {
        int pw = (int)std::lround(dw * g_scale), ph = (int)std::lround(dh * g_scale);
        int d1 = pw - kt->pw; if (d1 < 0) d1 = -d1;
        int d2 = ph - kt->ph; if (d2 < 0) d2 = -d2;
        if (d1 <= 1 && d2 <= 1) {
            pw = kt->pw; ph = kt->ph;
            int px = (int)std::lround(dx * g_scale), py = (int)std::lround(dy * g_scale);
            if (draw_blit_1to1(texture, (float)px, (float)py, (float)pw, (float)ph)) return true;
        }
    }
    float sx = 0, sy = 0, sw = (float)kt->pw, sh = (float)kt->ph;
    if (srcrect) {
        sx = srcrect->x * g_scale; sy = srcrect->y * g_scale;
        sw = srcrect->w * g_scale; sh = srcrect->h * g_scale;
    }
    float tr = kt->rmod / 255.0f, tg = kt->gmod / 255.0f, tb = kt->bmod / 255.0f, ta = kt->amod / 255.0f;
    if (angle == 0.0 || dw <= 0 || dh <= 0 || sw <= 0 || sh <= 0) {
        if (angle == 0.0) {
            int px = (int)std::lround(dx * g_scale), py = (int)std::lround(dy * g_scale);
            int pw = (int)std::lround(dw * g_scale), ph = (int)std::lround(dh * g_scale);
            if (kt->blend != SDL_BLENDMODE_NONE)
                blit_scaled_tv(kt, px, py, pw, ph, sx, sy, sx + sw, sy + sh, tr, tg, tb, ta, kt->blend);
            else
                blit_scaled_tv(kt, px, py, pw, ph, sx, sy, sx + sw, sy + sh, tr, tg, tb, ta, SDL_BLENDMODE_NONE);
            return true;
        }
    }
    // rotated quad path
    float cx = dx + dw * 0.5f, cy = dy + dh * 0.5f;
    if (center) { cx = dx + center->x; cy = dy + center->y; }
    float rad = (float)(angle * 3.14159265358979323846 / 180.0);
    float c = std::cos(rad), s = std::sin(rad);
    float corners[4][2] = {
        { dx, dy }, { dx + dw, dy }, { dx + dw, dy + dh }, { dx, dy + dh }
    };
    float dst[4][2];
    for (int i = 0; i < 4; i++) {
        float vx = corners[i][0] - cx, vy = corners[i][1] - cy;
        dst[i][0] = cx + vx * c - vy * s;
        dst[i][1] = cy + vx * s + vy * c;
    }
    float u0 = sx / kt->pw, v0 = sy / kt->ph;
    float u1 = (sx + sw) / kt->pw, v1 = (sy + sh) / kt->ph;
    float uv[4][2] = { { u0, v0 }, { u1, v0 }, { u1, v1 }, { u0, v1 } };
    float col[4][4] = { { 1, 1, 1, 1 }, { 1, 1, 1, 1 }, { 1, 1, 1, 1 }, { 1, 1, 1, 1 } };
    renderer_draw_quad(kt, dst, uv, col, kt->blend, true, tr, tg, tb, ta);
    return true;
}

// Fast path for the 4-vertex / 6-index quad used by Engine::renderTextureLight:
// axis-aligned, unrotated, texture covering uv (0,0)-(1,1) (or any sub-rect
// expressed as a uv rectangle), per-vertex colours interpolated bilinearly.
// Falls back to the generic triangle rasterizer otherwise.
static bool try_quad_fast(KyTexture* kt, const SDL_Vertex* v, const int* idx)
{
    if (!kt || !kt->rgb) return false;
    const int q[4] = { idx ? idx[0] : 0, idx ? idx[1] : 1, idx ? idx[2] : 2, idx ? idx[3] : 4 };
    // vertices given as (topleft, topright, bottomright, bottomleft) with indices 0,1,2,2,3,0
    const SDL_Vertex* a = &v[q[0]]; const SDL_Vertex* b = &v[q[1]];
    const SDL_Vertex* c = &v[q[2]]; const SDL_Vertex* d = &v[q[3]];
    if (a->position.x != d->position.x || b->position.x != c->position.x) return false;
    if (a->position.y != b->position.y || c->position.y != d->position.y) return false;
    if (!(b->position.x > a->position.x && c->position.y > a->position.y)) return false;
    KyTexture* dst = g_renderer.target ? g_renderer.target : g_main_target;
    if (!dst || !dst->rgb) return false;
    int dx0 = (int)std::lround(a->position.x * g_scale), dy0 = (int)std::lround(a->position.y * g_scale);
    int dx1 = (int)std::lround(b->position.x * g_scale), dy1 = (int)std::lround(c->position.y * g_scale);
    int dw = dx1 - dx0, dh = dy1 - dy0;
    if (dw <= 0 || dh <= 0) return true;
    float sx0 = a->tex_coord.x * kt->pw, sy0 = a->tex_coord.y * kt->ph;
    float sx1 = b->tex_coord.x * kt->pw, sy1 = c->tex_coord.y * kt->ph;
    float col[4][4];
    const SDL_Vertex* vs[4] = { a, b, c, d };
    for (int i = 0; i < 4; i++)
    {
        col[i][0] = vs[i]->color.r; col[i][1] = vs[i]->color.g;
        col[i][2] = vs[i]->color.b; col[i][3] = vs[i]->color.a;
    }
    blit_scaled_light_tv(kt, dx0, dy0, dw, dh, sx0, sy0, sx1, sy1, col, kt->blend);
    return true;
}

bool SDL_RenderGeometry(SDL_Renderer* renderer, SDL_Texture* texture,
                        const SDL_Vertex* vertices, int num_vertices,
                        const int* indices, int num_indices)
{
    (void)renderer;
    if (!vertices || num_indices <= 0) return false;
    KyTexture* kt = KTX(texture);
    if (num_vertices == 4 && num_indices == 6 && try_quad_fast(kt, vertices, indices)) return true;
    float tr = kt ? kt->rmod / 255.0f : 1.0f;
    float tg = kt ? kt->gmod / 255.0f : 1.0f;
    float tb = kt ? kt->bmod / 255.0f : 1.0f;
    float ta = kt ? kt->amod / 255.0f : 1.0f;
    uint32_t blend = kt ? kt->blend : SDL_BLENDMODE_BLEND;
    for (int k = 0; k + 2 < num_indices; k += 3) {
        int i0 = indices ? indices[k] : k;
        int i1 = indices ? indices[k + 1] : k + 1;
        int i2 = indices ? indices[k + 2] : k + 2;
        const SDL_Vertex& a = vertices[i0];
        const SDL_Vertex& b = vertices[i1];
        const SDL_Vertex& c = vertices[i2];
        float p[3][2] = {
            { a.position.x * g_scale, a.position.y * g_scale },
            { b.position.x * g_scale, b.position.y * g_scale },
            { c.position.x * g_scale, c.position.y * g_scale } };
        float uv[3][2] = {
            { a.tex_coord.x, a.tex_coord.y },
            { b.tex_coord.x, b.tex_coord.y },
            { c.tex_coord.x, c.tex_coord.y } };
        float col[3][4] = {
            { a.color.r, a.color.g, a.color.b, a.color.a },
            { b.color.r, b.color.g, b.color.b, b.color.a },
            { c.color.r, c.color.g, c.color.b, c.color.a } };
        raster_tri_public(kt, p, uv, col, blend, tr, tg, tb, ta);
    }
    return true;
}

bool SDL_RenderGeometryRaw(SDL_Renderer* renderer, SDL_Texture* texture,
                           const float* xy, int xy_stride, const SDL_FColor* color, int color_stride,
                           const float* uv, int uv_stride, int num_vertices,
                           const void* indices, int num_indices, int size_indices)
{
    (void)renderer; (void)texture; (void)xy; (void)xy_stride; (void)color; (void)color_stride;
    (void)uv; (void)uv_stride; (void)num_vertices; (void)indices; (void)num_indices; (void)size_indices;
    return true;
}
bool SDL_RenderReadPixels_stub(SDL_Renderer* r, const SDL_Rect* rect) { (void)r; (void)rect; return true; }
bool SDL_SetRenderVSync(SDL_Renderer* r, int vsync) { (void)r; (void)vsync; return true; }
bool SDL_RenderPresent_dummy(void) { return true; }
bool SDL_GetRenderVSync(SDL_Renderer* r, int* vsync) { (void)r; if (vsync) *vsync = 1; return true; }

// Pixel-exact fast path for the very common "1:1 blit of a texture onto a
// target" case (SubScene tiles, UI icons, etc.). Integer math, no trig, no
// per-pixel float scale factors.
bool draw_blit_1to1(SDL_Texture* ktx, float dx, float dy, float dw, float dh)
{
    KyTexture* kt = KTX(ktx);
    if (!kt || !kt->rgb) return false;
    KyTexture* dst = g_renderer.target ? g_renderer.target : g_main_target;
    if (!dst || !dst->rgb) return false;
    int sw = kt->pw, sh = kt->ph;
    if (sw <= 0 || sh <= 0) return false;
    // adv_kys: world zoom - dw/dh are the destination size in px (may be
    // fractional).  Nearest-neighbour mapping uses the *fractional* rect so
    // multi-tile sprites (e.g. a table split in 4 tiles) tile seamlessly:
    // rounding each tile's size to an integer shifted the seams by 1 px and
    // the table looked torn apart.
    int rw = (int)std::lround(dw), rh = (int)std::lround(dh);
    if (dw > 0.0f && dh > 0.0f && (std::fabs(dw - (float)sw) > 0.01f || std::fabs(dh - (float)sh) > 0.01f))
    {
        const bool has_a = kt->has_alpha && kt->a;
        const bool ident = kt->rmod == 255 && kt->gmod == 255 && kt->bmod == 255 && kt->amod == 255;
        if (ident && (!has_a || kt->blend == SDL_BLENDMODE_BLEND))
        {
            int bx0 = (int)std::floor(dx), by0 = (int)std::floor(dy);
            int bx1 = (int)std::ceil(dx + dw), by1 = (int)std::ceil(dy + dh);
            if (bx0 < 0) bx0 = 0; if (by0 < 0) by0 = 0;
            if (bx1 > dst->pw) bx1 = dst->pw; if (by1 > dst->ph) by1 = dst->ph;
            if (bx1 <= bx0 || by1 <= by0) return true;
            const float sxk = (float)sw / dw, syk = (float)sh / dh;
            for (int y = by0; y < by1; y++)
            {
                int sy = (int)((y - dy) * syk);
                if (sy < 0) sy = 0; if (sy >= sh) sy = sh - 1;
                const uint8_t* srow = kt->rgb + (size_t)sy * sw;
                uint8_t* drow = dst->rgb + (size_t)y * dst->pw;
                const size_t arow = (size_t)sy * sw;
                for (int x = bx0; x < bx1; x++)
                {
                    int sx = (int)((x - dx) * sxk);
                    if (sx < 0) sx = 0; if (sx >= sw) sx = sw - 1;
                    if (has_a && !tex_alpha(kt->a, arow + sx)) continue;
                    drow[x] = srow[sx];
                }
            }
            return true;
        }
        // non-identity falls through to the unscaled path only for exact 1:1
    }
    if (rw <= 0 || rh <= 0) { rw = sw; rh = sh; }
    int x0 = (int)std::lround(dx), y0 = (int)std::lround(dy);
    int x1 = x0 + sw, y1 = y0 + sh;
    int cx0 = x0 < 0 ? 0 : x0, cy0 = y0 < 0 ? 0 : y0;
    int cx1 = x1 > dst->pw ? dst->pw : x1, cy1 = y1 > dst->ph ? dst->ph : y1;
    if (cx1 <= cx0 || cy1 <= cy0) return true;
    const uint8_t* srow_base = kt->rgb + (size_t)(cy0 - y0) * sw + (cx0 - x0);
    uint8_t* drow_base = dst->rgb + (size_t)cy0 * dst->pw + cx0;
    const int w = cx1 - cx0, h = cy1 - cy0;
    const bool has_a = kt->has_alpha && kt->a;
    const uint32_t blend = kt->blend;
    const int rmod = kt->rmod, gmod = kt->gmod, bmod = kt->bmod, amod = kt->amod;
    // adv_kys fast path: palette-indexed tile with 1-bit alpha, identity colour
    // and BLEND -> coalesced opaque-span copies (modelled on PAL's direct
    // framebuffer blit; most tile rows are fully opaque so memcpy dominates).
    if (blend == SDL_BLENDMODE_BLEND && has_a && rmod == 255 && gmod == 255 && bmod == 255 && amod == 255) {
        // 1-bit alpha tile: opaque spans copied with memcpy, transparent
        // skipped; the loop works a byte (8 px) at a time on the alpha plane
        // (the atlas alpha plane lives in flash; fewer, wider loads help)
        for (int yy = 0; yy < h; yy++) {
            const uint8_t* s = srow_base + (size_t)yy * sw;
            uint8_t* d = drow_base + (size_t)yy * dst->pw;
            const size_t abase = (size_t)(cy0 + yy - y0) * sw + (cx0 - x0);
            const uint8_t* ab = kt->a;
            int pos = 0;
            while (pos < w) {
                if (((abase + pos) & 7) == 0 && pos + 8 <= w) {
                    uint8_t byte = ab[(abase + pos) >> 3];
                    if (byte == 0) { pos += 8; continue; }
                    if (byte == 0xFF) {
                        int st = pos;
                        pos += 8;
                        while (pos + 8 <= w && ab[(abase + pos) >> 3] == 0xFF) pos += 8;
                        while (pos < w && ((abase + pos) & 7) == 0 && ab[(abase + pos) >> 3] == 0xFF) pos += 8;
                        std::memcpy(d + st, s + st, (size_t)(pos - st));
                        continue;
                    }
                }
                if (!((ab[(abase + pos) >> 3] >> ((abase + pos) & 7)) & 1)) { pos++; continue; }
                int st = pos;
                pos++;
                while (pos < w && ((ab[(abase + pos) >> 3] >> ((abase + pos) & 7)) & 1)) pos++;
                std::memcpy(d + st, s + st, (size_t)(pos - st));
            }
        }
        return true;
    }
    if (blend == SDL_BLENDMODE_NONE) {
        for (int yy = 0; yy < h; yy++) {
            const uint8_t* s = srow_base + (size_t)yy * sw;
            uint8_t* d = drow_base + (size_t)yy * dst->pw;
            if (has_a) {
                for (int xx = 0; xx < w; xx++) if (tex_alpha(kt->a, (size_t)(cy0 + yy - y0) * sw + (cx0 + xx - x0))) d[xx] = s[xx];
            } else {
                std::memcpy(d, s, (size_t)w);
            }
        }
        return true;
    }
    for (int yy = 0; yy < h; yy++) {
        const uint8_t* s = srow_base + (size_t)yy * sw;
        uint8_t* d = drow_base + (size_t)yy * dst->pw;
        if (blend == SDL_BLENDMODE_BLEND) {
            if (has_a) {
                for (int xx = 0; xx < w; xx++) {
                    if (!tex_alpha(kt->a, (size_t)(cy0 + yy - y0) * sw + (cx0 + xx - x0))) continue;
                    int al = amod;
                    if (al >= 255) { d[xx] = s[xx]; continue; }
                    int sr, sg, sb, dr, dg, db; unpack565(s[xx], sr, sg, sb);
                    if (rmod != 255) sr = sr * rmod / 255;
                    if (gmod != 255) sg = sg * gmod / 255;
                    if (bmod != 255) sb = sb * bmod / 255;
                    unpack565(d[xx], dr, dg, db);
                    d[xx] = rgb565((sr * al + dr * (255 - al)) / 255,
                                   (sg * al + dg * (255 - al)) / 255,
                                   (sb * al + db * (255 - al)) / 255);
                }
            } else {
                if (amod >= 255) {
                    for (int xx = 0; xx < w; xx++) d[xx] = s[xx];
                } else {
                    for (int xx = 0; xx < w; xx++) {
                        int sr, sg, sb, dr, dg, db; unpack565(s[xx], sr, sg, sb);
                        unpack565(d[xx], dr, dg, db);
                        d[xx] = rgb565((sr * amod + dr * (255 - amod)) / 255,
                                       (sg * amod + dg * (255 - amod)) / 255,
                                       (sb * amod + db * (255 - amod)) / 255);
                    }
                }
            }
        } else {
            for (int xx = 0; xx < w; xx++) {
                int sr, sg, sb, dr, dg, db; unpack565(s[xx], sr, sg, sb);
                unpack565(d[xx], dr, dg, db);
                int nr = dr + sr, ng = dg + sg, nb = db + sb;
                d[xx] = rgb565(nr > 255 ? 255 : nr, ng > 255 ? 255 : ng, nb > 255 ? 255 : nb);
            }
        }
    }
    return true;
}
