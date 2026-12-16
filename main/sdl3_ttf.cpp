// SDL3_ttf compatibility using a compact bitmap font file (font/chinese.ttf
// with the KYSBMF1 magic). Glyphs are fetched from SD on demand into a small
// cache so the font costs only a few KB of RAM.
#include "SDL3_ttf/SDL_ttf.h"
#include "sdl3_internal.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <vector>

struct TTF_Font
{
    std::FILE* fp = nullptr;
    int cell_w = 16, cell_h = 16, ascent = 13, line_h = 16;
    uint32_t glyph_count = 0;
    uint32_t index_off = 0, data_off = 0;
    float ptsize = 16;
    std::vector<uint32_t> cps;     // codepoints (sorted)
    std::vector<uint32_t> offs;    // data offsets
    // tiny glyph cache
    struct Cache { uint32_t cp = 0; uint8_t* bmp = nullptr; };
    Cache cache[32];
};

static const char BM_MAGIC[8] = { 'K','Y','S','B','M','F','1','\0' };

static uint16_t rd16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t rd32(const uint8_t* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }

int TTF_Init(void) { return 0; }
void TTF_Quit(void) {}

TTF_Font* TTF_OpenFont(const char* file, float ptsize)
{
    if (!file) return nullptr;
    std::FILE* fp = std::fopen(file, "rb");
    if (!fp) { set_error("font open failed"); return nullptr; }
    uint8_t hdr[32];
    if (std::fread(hdr, 1, 32, fp) != 32 || std::memcmp(hdr, BM_MAGIC, 8) != 0) {
        std::fclose(fp);
        set_error("not a bitmap font");
        return nullptr;
    }
    auto* f = new TTF_Font();
    f->fp = fp;
    f->cell_w = rd16(hdr + 8);
    f->cell_h = rd16(hdr + 10);
    f->ascent = rd16(hdr + 12);
    f->line_h = rd16(hdr + 14);
    f->glyph_count = rd32(hdr + 16);
    f->index_off = rd32(hdr + 20);
    f->data_off = rd32(hdr + 24);
    f->ptsize = ptsize;
    f->cps.resize(f->glyph_count);
    f->offs.resize(f->glyph_count);
    std::fseek(fp, (long)f->index_off, SEEK_SET);
    for (uint32_t i = 0; i < f->glyph_count; i++) {
        uint8_t e[8];
        if (std::fread(e, 1, 8, fp) != 8) break;
        f->cps[i] = rd32(e);
        f->offs[i] = rd32(e + 4);
    }
    return f;
}

void TTF_CloseFont(TTF_Font* font)
{
    if (!font) return;
    for (auto& c : font->cache) std::free(c.bmp);
    if (font->fp) std::fclose(font->fp);
    delete font;
}

static const uint8_t* ttf_glyph(TTF_Font* f, uint32_t cp)
{
    for (auto& c : f->cache) if (c.bmp && c.cp == cp) return c.bmp;
    // binary search
    size_t lo = 0, hi = f->cps.size();
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        if (f->cps[mid] == cp) {
            size_t slot = cp & 31;
            auto& c = f->cache[slot];
            if (!c.bmp) c.bmp = (uint8_t*)std::malloc((size_t)f->cell_w * f->cell_h);
            if (!c.bmp) return nullptr;
            std::fseek(f->fp, (long)f->offs[mid], SEEK_SET);
            if (std::fread(c.bmp, 1, (size_t)f->cell_w * f->cell_h, f->fp) != (size_t)f->cell_w * f->cell_h) return nullptr;
            c.cp = cp;
            return c.bmp;
        }
        if (f->cps[mid] < cp) lo = mid + 1; else hi = mid;
    }
    return nullptr;
}

// Decode next UTF-8 codepoint; returns bytes consumed (0 at end).
static int utf8_next(const char* s, uint32_t& cp)
{
    const uint8_t* p = (const uint8_t*)s;
    if (!p[0]) { cp = 0; return 0; }
    if (p[0] < 0x80) { cp = p[0]; return 1; }
    if ((p[0] & 0xE0) == 0xC0) { cp = ((p[0] & 0x1F) << 6) | (p[1] & 0x3F); return 2; }
    if ((p[0] & 0xF0) == 0xE0) { cp = ((p[0] & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F); return 3; }
    cp = ((p[0] & 0x07) << 18) | ((p[1] & 0x3F) << 12) | ((p[2] & 0x3F) << 6) | (p[3] & 0x3F); return 4;
}

SDL_Surface* TTF_RenderText_Blended(TTF_Font* font, const char* text, size_t length, SDL_Color fg)
{
    if (!font || !text) return nullptr;
    (void)length;
    int size = (int)(font->ptsize + 0.5f);
    if (size < 1) size = 1;
    // measure
    int w = 0, nchar = 0;
    for (const char* p = text; *p;) {
        uint32_t cp; int adv = utf8_next(p, cp); if (!adv) break;
        p += adv;
        w += (cp < 128) ? size / 2 : size;
        nchar++;
    }
    if (w <= 0) w = 1;
    SDL_Surface* s = SDL_CreateSurface(w, size, SDL_PIXELFORMAT_RGBA8888);
    if (!s) return nullptr;
    uint8_t* dst = (uint8_t*)s->pixels;
    int x = 0;
    for (const char* p = text; *p;) {
        uint32_t cp; int adv = utf8_next(p, cp); if (!adv) break;
        p += adv;
        int cw = (cp < 128) ? size / 2 : size;
        const uint8_t* glyph = ttf_glyph(font, cp);
        if (glyph) {
            int gw = (cp < 128) ? cw : cw;
            for (int gy = 0; gy < size; gy++) {
                int sy = gy * font->cell_h / size;
                if (sy >= font->cell_h) sy = font->cell_h - 1;
                for (int gx = 0; gx < gw; gx++) {
                    int sx = gx * font->cell_w / gw;
                    if (sx >= font->cell_w) sx = font->cell_w - 1;
                    uint8_t a = glyph[sy * font->cell_w + sx];
                    if (!a) continue;
                    uint8_t* q = dst + (size_t)gy * s->pitch + (x + gx) * 4;
                    q[0] = (uint8_t)((a * fg.a) / 255);   // A
                    q[1] = fg.b;
                    q[2] = fg.g;
                    q[3] = fg.r;
                }
            }
        }
        x += cw;
    }
    return s;
}
