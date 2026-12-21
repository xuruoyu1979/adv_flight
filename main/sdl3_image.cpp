// SDL3_image compatibility: PNG/JPEG/etc via stb_image plus the pre-scaled
// raw formats ("KYSIMG1"/"KYSIMG2") used by the adv_kys converted resources.
#include "SDL3_image/SDL_image.h"
#include "sdl3_internal.h"

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

#include <cstdio>
#include <cstring>
#include <cstdlib>
extern "C" uint32_t kys_heap_free(void);
extern "C" uint32_t kys_heap_largest(void);

// Set when the last IMG_Load/IMG_Load_IO returned a pre-scaled KYSIMG2 surface:
// the surface's w/h are the LOGICAL size while its pixels are pw x ph.
int g_img_pw = 0, g_img_ph = 0;
void* g_img2_rgb = nullptr;
void* g_img2_a = nullptr;
int g_img2_has_a = 0;

static SDL_Surface* decode_img2(const uint8_t* d, size_t size)
{
    if (size < 18) return nullptr;
    int lw = d[8] | (d[9] << 8), lh = d[10] | (d[11] << 8);
    int pw = d[12] | (d[13] << 8), ph = d[14] | (d[15] << 8);
    int has_a = d[16];
    if (lw <= 0 || lh <= 0 || pw <= 0 || ph <= 0) return nullptr;
    size_t n = (size_t)pw * ph;
    size_t need = n * (has_a ? 3 : 2);
    if (size < 18 + need) return nullptr;
    // single block: n palette bytes + optional 1-bit alpha plane
    size_t asz = has_a ? (n + 7) / 8 : 0;
    uint8_t* rgb = (uint8_t*)std::malloc(n + asz);
    uint8_t* a = has_a ? rgb + n : nullptr;
    if (!rgb) return nullptr;
    {
        // RGB565 payload -> 256-colour palette index
        const uint8_t* src = d + 18;
        for (size_t i = 0; i < n; i++) { uint16_t c = (uint16_t)(src[i * 2] | (src[i * 2 + 1] << 8)); int r = ((c >> 11) & 31) * 255 / 31, g = ((c >> 5) & 63) * 255 / 63, b = (c & 31) * 255 / 31; rgb[i] = rgb565(r, g, b); }
    }
    if (has_a)
    {
        std::memset(a, 0, asz);
        const uint8_t* src_a = d + 18 + n * 2;
        for (size_t i = 0; i < n; i++) if (src_a[i] >= 128) a[i >> 3] |= (uint8_t)(1u << (i & 7));
    }
    SDL_Surface* s = new SDL_Surface();
    std::memset(s, 0, sizeof(SDL_Surface));
    s->format = SDL_PIXELFORMAT_RGBA8888; s->refcount = 1;
    s->w = lw; s->h = lh;
    g_img2_rgb = rgb; g_img2_a = a; g_img2_has_a = has_a ? 1 : 0;
    g_img_pw = pw; g_img_ph = ph;
    return s;
}

static SDL_Surface* decode_img1(const uint8_t* d, size_t size)
{
    if (size < 13) return nullptr;
    int w = d[8] | (d[9] << 8), h = d[10] | (d[11] << 8);
    int has_a = d[12];
    size_t need = (size_t)w * h * (has_a ? 3 : 2);
    if (size < 13 + need) return nullptr;
    SDL_Surface* s = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_RGBA8888);
    if (!s) return nullptr;
    uint8_t* p = (uint8_t*)s->pixels;
    const uint8_t* q = d + 13;
    const uint8_t* a = q + (size_t)w * h * 2;
    for (size_t i = 0; i < (size_t)w * h; i++) {
        uint16_t c = (uint16_t)(q[i * 2] | (q[i * 2 + 1] << 8));
        int r = ((c >> 11) & 31) * 255 / 31;
        int g = ((c >> 5) & 63) * 255 / 63;
        int b = (c & 31) * 255 / 31;
        uint8_t* o = p + i * 4;
        o[0] = has_a ? a[i] : 255; o[1] = (uint8_t)b; o[2] = (uint8_t)g; o[3] = (uint8_t)r;
    }
    return s;
}

SDL_Surface* IMG_Load_IO(SDL_IOStream* src, bool closeio)
{
    if (!src) return nullptr;
    Sint64 size = SDL_GetIOSize(src);
    if (size <= 0 || size > 16 * 1024 * 1024) { if (closeio) SDL_CloseIO(src); return nullptr; }
    unsigned char* buf = (unsigned char*)std::malloc((size_t)size);
    if (!buf) { if (closeio) SDL_CloseIO(src); return nullptr; }
    SDL_SeekIO(src, 0, SDL_IO_SEEK_SET);
    size_t got = SDL_ReadIO(src, buf, (size_t)size);
    if (closeio) SDL_CloseIO(src);
    if ((Sint64)got != size) { std::free(buf); return nullptr; }

    g_img_pw = g_img_ph = 0;
    SDL_Surface* s = nullptr;
    if (size > 16 && std::memcmp(buf, "KYSIMG2\0", 8) == 0) {
        s = decode_img2(buf, size);
    } else if (size > 12 && std::memcmp(buf, "KYSIMG1\0", 8) == 0) {
        s = decode_img1(buf, size);
    } else {
        int w = 0, h = 0, n = 0;
        unsigned char* px = stbi_load_from_memory(buf, (int)size, &w, &h, &n, 4);
        if (px) {
            s = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_RGBA8888);
            if (s) {
                uint8_t* p = (uint8_t*)s->pixels;
                for (int i = 0; i < w * h; i++) {
                    uint8_t* o = p + i * 4;
                    o[0] = px[i * 4 + 3]; o[1] = px[i * 4 + 2]; o[2] = px[i * 4 + 1]; o[3] = px[i * 4];
                }
            }
            stbi_image_free(px);
        }
    }
    std::free(buf);
    return s;
}

SDL_Surface* IMG_Load(const char* file)
{
    static int dbg = 0;
    if (!file) return nullptr;
    g_img_pw = g_img_ph = 0;
    g_img2_rgb = nullptr; g_img2_a = nullptr; g_img2_has_a = 0;
    std::FILE* f = std::fopen(file, "rb");
    if (!f) { if (dbg < 5) { printf("[kys] IMG_Load fopen fail %s\n", file); dbg++; } return nullptr; }
    char magic[8];
    if (std::fread(magic, 1, 8, f) != 8) { std::fclose(f); return nullptr; }
    if (std::memcmp(magic, "KYSIMG2\0", 8) == 0) {
        uint8_t hdr[10];
        if (std::fread(hdr, 1, 10, f) != 10) { std::fclose(f); return nullptr; }
        int lw = hdr[0] | (hdr[1] << 8), lh = hdr[2] | (hdr[3] << 8);
        int pw = hdr[4] | (hdr[5] << 8), ph = hdr[6] | (hdr[7] << 8);
        int has_a = hdr[8] != 0;
        if (lw <= 0 || lh <= 0 || pw <= 0 || ph <= 0) { std::fclose(f); return nullptr; }
        size_t n = (size_t)pw * ph;
        size_t asz = has_a ? (n + 7) / 8 : 0;
        uint8_t* rgb = (uint8_t*)std::malloc(n + asz);
        uint8_t* a = has_a ? rgb + n : nullptr;
        bool ok = rgb != nullptr;
        // adv_kys: stream the RGB565 payload through a small stack chunk and
        // convert to palette indices on the fly (no n*2 temp buffer: large
        // 0.75-scale tiles could not afford it at low heap).
        if (ok)
        {
            enum { kChunk = 128 };
            uint8_t buf[kChunk * 2];
            size_t done = 0;
            while (done < n)
            {
                size_t cnt = n - done; if (cnt > kChunk) cnt = kChunk;
                if (std::fread(buf, 2, cnt, f) != cnt) { ok = false; break; }
                for (size_t i = 0; i < cnt; i++)
                {
                    uint16_t c = (uint16_t)(buf[i * 2] | (buf[i * 2 + 1] << 8));
                    int rr = ((c >> 11) & 31) * 255 / 31, gg = ((c >> 5) & 63) * 255 / 63, bb = (c & 31) * 255 / 31;
                    rgb[done + i] = rgb565(rr, gg, bb);
                }
                done += cnt;
            }
        }
        if (ok && has_a)
        {
            // read the alpha plane in small chunks and pack it to 1 bit (opaque >= 128)
            std::memset(a, 0, asz);
            enum { kAChunk = 256 };
            uint8_t abuf[kAChunk];
            size_t done = 0;
            while (done < n)
            {
                size_t cnt = n - done; if (cnt > kAChunk) cnt = kAChunk;
                if (std::fread(abuf, 1, cnt, f) != cnt) { ok = false; break; }
                for (size_t i = 0; i < cnt; i++) if (abuf[i] >= 128) a[(done + i) >> 3] |= (uint8_t)(1u << ((done + i) & 7));
                done += cnt;
            }
        }
        std::fclose(f);
        if (!ok) {
            size_t pt = 0, pl = 0; kys_pool_info(&pt, &pl);
            if (dbg < 20) { printf("[kys] IMG_Load payload fail %s n=%d pool=%u/%u free=%u largest=%u\n", file, (int)n, (unsigned)pt, (unsigned)pl, (unsigned)kys_heap_free(), (unsigned)kys_heap_largest()); dbg++; }
            if (rgb) std::free(rgb);
            return nullptr;
        }
        // "lazy" surface: w/h = logical size, no pixel buffer (the payload goes
        // straight into the texture in SDL_CreateTextureFromSurface)
        SDL_Surface* s = new SDL_Surface();
        std::memset(s, 0, sizeof(SDL_Surface));
        s->format = SDL_PIXELFORMAT_RGBA8888; s->refcount = 1;
        s->w = lw; s->h = lh; s->pitch = 0; s->pixels = nullptr;
        g_img2_rgb = rgb; g_img2_a = a; g_img2_has_a = has_a;
        g_img_pw = pw; g_img_ph = ph;
        return s;
    }
    std::fclose(f);
    int w = 0, h = 0, n = 0;
    unsigned char* px = stbi_load(file, &w, &h, &n, 4);
    if (!px) return nullptr;
    SDL_Surface* s = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_RGBA8888);
    if (s) {
        uint8_t* p = (uint8_t*)s->pixels;
        for (int i = 0; i < w * h; i++) {
            uint8_t* o = p + i * 4;
            o[0] = px[i * 4 + 3]; o[1] = px[i * 4 + 2]; o[2] = px[i * 4 + 1]; o[3] = px[i * 4];
        }
    }
    stbi_image_free(px);
    return s;
}

SDL_Texture* IMG_LoadTexture(SDL_Renderer* renderer, const char* file)
{
    SDL_Surface* s = IMG_Load(file);
    if (!s) return nullptr;
    SDL_Texture* t = SDL_CreateTextureFromSurface(renderer, s);
    SDL_DestroySurface(s);
    return t;
}

bool IMG_SavePNG_IO(SDL_Surface* surface, SDL_IOStream* dst, bool closeio)
{
    (void)surface; (void)dst;
    if (closeio && dst) SDL_CloseIO(dst);
    return false;
}
