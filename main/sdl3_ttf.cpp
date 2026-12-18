// SDL3_ttf compatibility using a compact bitmap font file (font/chinese.ttf
// with the KYSBMF1 magic). Glyphs are fetched from SD on demand into a small
// cache so the font costs only a few KB of RAM.
#include "SDL3_ttf/SDL_ttf.h"
#include "sdl3_internal.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#include <vector>

// adv_kys: FATFS file handles are expensive (4 KB each, max 4 open files),
// so all TTF_Font objects share a single cached handle per file instead of
// keeping one (plus one for the .idx) per font size.
struct SharedFile
{
    std::FILE* fp = nullptr;
    std::string path;
    std::FILE* get(const std::string& p)
    {
        if (fp && path == p) return fp;
        if (fp) { std::fclose(fp); fp = nullptr; }
        fp = std::fopen(p.c_str(), "rb");
        path = p;
        return fp;
    }
    void close() { if (fp) { std::fclose(fp); fp = nullptr; } path.clear(); }
};
static SharedFile g_ttf_file, g_idx_file;

struct TTF_Font
{
    std::FILE* fp = nullptr;         // (unused; see g_ttf_file)
    int cell_w = 16, cell_h = 16, ascent = 13, line_h = 16;
    uint32_t glyph_count = 0;
    uint32_t index_off = 0, data_off = 0;
    std::FILE* idxfp = nullptr;      // (unused; see g_idx_file)
    std::string file;                // path to the .ttf (glyph data)
    std::string idxfile;             // path to the .idx (direct codepoint table)
    float ptsize = 16;
    // adv_kys: the codepoint index stays on SD; read entries on demand
    // (was two std::vector<uint32_t> = 22.6 KB per opened size).
    // tiny glyph cache
    struct Cache { uint32_t cp = 0; uint8_t* bmp = nullptr; };
    Cache cache[2];
};

static const char BM_MAGIC[8] = { 'K','Y','S','B','M','F','1','\0' };

static uint16_t rd16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t rd32(const uint8_t* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }

int TTF_Init(void) { return 0; }
void TTF_Quit(void) {}

TTF_Font* TTF_OpenFont(const char* file, float ptsize)
{
    if (!file) return nullptr;
    std::FILE* fp = g_ttf_file.get(file);
    if (!fp) { set_error("font open failed"); return nullptr; }
    std::fseek(fp, 0, SEEK_SET);
    uint8_t hdr[32];
    if (std::fread(hdr, 1, 32, fp) != 32 || std::memcmp(hdr, BM_MAGIC, 8) != 0) {
        g_ttf_file.close();
        set_error("not a bitmap font");
        return nullptr;
    }
    auto* f = new TTF_Font();
    f->file = file;
    f->cell_w = rd16(hdr + 8);
    f->cell_h = rd16(hdr + 10);
    f->ascent = rd16(hdr + 12);
    f->line_h = rd16(hdr + 14);
    f->glyph_count = rd32(hdr + 16);
    f->index_off = rd32(hdr + 20);
    f->data_off = rd32(hdr + 24);
    f->ptsize = ptsize;
    {
        std::string ip = file;
        if (ip.size() > 4 && ip.compare(ip.size() - 4, 4, ".ttf") == 0) ip = ip.substr(0, ip.size() - 4);
        ip += ".idx";
        f->idxfile = ip;
    }
    return f;
}

void TTF_CloseFont(TTF_Font* font)
{
    if (!font) return;
    for (auto& c : font->cache) std::free(c.bmp);
    delete font;
}

static const uint8_t* ttf_glyph(TTF_Font* f, uint32_t cp)
{
    for (auto& c : f->cache) if (c.bmp && c.cp == cp) return c.bmp;
    // binary search
    std::FILE* fp = g_ttf_file.get(f->file);
    if (!fp) return nullptr;
    uint32_t off = 0;
    if (!f->idxfile.empty() && cp < 65536) {
        std::FILE* ifp = g_idx_file.get(f->idxfile);
        if (ifp) {
            uint8_t t[4];
            std::fseek(ifp, (long)(cp * 4), SEEK_SET);
            if (std::fread(t, 1, 4, ifp) != 4) return nullptr;
            off = rd32(t);
            if (!off) return nullptr;
            fp = g_ttf_file.get(f->file);   // the shared handle may have been switched? (it isn't; same list)
        }
    }
    if (!off) {
        size_t lo = 0, hi = f->glyph_count;
        bool found = false;
        while (lo < hi) {
            size_t mid = (lo + hi) / 2;
            uint8_t e[8];
            std::fseek(fp, (long)(f->index_off + mid * 8), SEEK_SET);
            if (std::fread(e, 1, 8, fp) != 8) return nullptr;
            uint32_t mcp = rd32(e);
            if (mcp == cp) { off = rd32(e + 4); found = true; break; }
            if (mcp < cp) lo = mid + 1; else hi = mid;
        }
        if (!found) return nullptr;
    }
    {
        size_t slot = cp & 1;
        auto& c = f->cache[slot];
        if (!c.bmp) c.bmp = (uint8_t*)std::malloc((size_t)f->cell_w * f->cell_h);
        if (!c.bmp) return nullptr;
        fp = g_ttf_file.get(f->file);
        if (!fp) return nullptr;
        std::fseek(fp, (long)off, SEEK_SET);
        if (std::fread(c.bmp, 1, (size_t)f->cell_w * f->cell_h, fp) != (size_t)f->cell_w * f->cell_h) return nullptr;
        c.cp = cp;
        return c.bmp;
    }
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

// ---------------------------------------------------------------------------
// FONT10: 10x10 1bpp bitmap font (Fusion Pixel 10px), drawn directly into the
// 8-bit indexed framebuffer (no glyph textures, no scaling).
// ---------------------------------------------------------------------------
struct Font10State
{
    std::FILE* fp = nullptr;
    uint32_t glyph_count = 0;
    uint8_t ascent = 9, descent = 1;
    uint16_t* cps = nullptr;      // sorted codepoint index (glyph_count entries)
    struct Entry { uint32_t cp = 0; uint8_t adv = 0; uint8_t bm[13]; uint32_t age = 0; };
    static const int kCache = 160;
    Entry cache[kCache];
    uint32_t clock = 0;
};
static Font10State g_f10;
static bool g_f10_tried = false;

extern "C" bool kys_font10_open(const char* path)
{
    if (g_f10_tried) return g_f10.fp != nullptr;
    g_f10_tried = true;
    std::FILE* fp = std::fopen(path, "rb");
    if (!fp) return false;
    uint8_t hdr[32];
    if (std::fread(hdr, 1, 32, fp) != 32 || std::memcmp(hdr, "FONT10\0\0", 8) != 0) { std::fclose(fp); return false; }
    uint32_t cnt = rd32(hdr + 12);
    g_f10.glyph_count = cnt;
    g_f10.ascent = hdr[22];
    g_f10.descent = hdr[23];
    g_f10.cps = (uint16_t*)std::malloc(cnt * 2);
    if (!g_f10.cps) { std::fclose(fp); return false; }
    // read the sorted codepoint index sequentially (records are fixed 16 bytes)
    {
        uint8_t rec[16];
        for (uint32_t i = 0; i < cnt; i++)
        {
            if (std::fread(rec, 1, 16, fp) != 16) { std::free(g_f10.cps); g_f10.cps = nullptr; std::fclose(fp); return false; }
            g_f10.cps[i] = (uint16_t)(rec[0] | (rec[1] << 8));
        }
    }
    g_f10.fp = fp;
    return true;
}

extern "C" bool kys_font10_glyph(uint32_t cp, const uint8_t** bm, int* adv)
{
    if (!g_f10.fp || !g_f10.cps || cp > 0xFFFF) return false;
    for (auto& e : g_f10.cache) if (e.cp == cp) { e.age = ++g_f10.clock; if (bm) *bm = e.bm; if (adv) *adv = e.adv; return true; }
    // binary search in the RAM codepoint index
    uint32_t lo = 0, hi = g_f10.glyph_count;
    while (lo < hi)
    {
        uint32_t mid = (lo + hi) / 2;
        uint16_t v = g_f10.cps[mid];
        if (v == cp) { lo = mid; break; }
        if (v < cp) lo = mid + 1; else hi = mid;
    }
    if (lo >= g_f10.glyph_count || g_f10.cps[lo] != cp) return false;
    uint8_t rec[16];
    std::fseek(g_f10.fp, (long)(32 + lo * 16), SEEK_SET);
    if (std::fread(rec, 1, 16, g_f10.fp) != 16) return false;
    Font10State::Entry* slot = nullptr;
    for (auto& e : g_f10.cache) if (e.cp == 0) { slot = &e; break; }
    if (!slot) { slot = &g_f10.cache[0]; for (auto& e : g_f10.cache) if (e.age < slot->age) slot = &e; }
    slot->cp = cp; slot->adv = rec[2]; std::memcpy(slot->bm, rec + 3, 13); slot->age = ++g_f10.clock;
    if (bm) *bm = slot->bm; if (adv) *adv = slot->adv;
    return true;
}

extern "C" int kys_font10_advance(uint32_t cp)
{
    const uint8_t* bm; int adv = 0;
    if (kys_font10_glyph(cp, &bm, &adv)) return adv;
    return cp < 0x80 ? 5 : 10;
}
