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

bool SDL_RenderGeometry(SDL_Renderer* renderer, SDL_Texture* texture,
                        const SDL_Vertex* vertices, int num_vertices,
                        const int* indices, int num_indices)
{
    (void)renderer; (void)num_vertices;
    if (!vertices || num_indices <= 0) return false;
    KyTexture* kt = KTX(texture);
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
