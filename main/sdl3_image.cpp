// SDL3_image compatibility: PNG/JPEG/etc via stb_image plus a tiny raw format
// ("KYSIMG1") used by the adv_kys converted resource pack.
#include "SDL3_image/SDL_image.h"
#include "sdl3_internal.h"

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

#include <cstdio>
#include <cstring>
#include <cstdlib>

static const char IMG_MAGIC[8] = { 'K','Y','S','I','M','G','1','\0' };

SDL_Surface* IMG_Load_IO(SDL_IOStream* src, bool closeio)
{
    if (!src) return nullptr;
    Sint64 size = SDL_GetIOSize(src);
    if (size <= 0 || size > 16 * 1024 * 1024) { if (closeio) SDL_CloseIO(src); return nullptr; }
    // read whole stream (only used for small in-memory textures in zip archives)
    unsigned char* buf = (unsigned char*)std::malloc((size_t)size);
    if (!buf) { if (closeio) SDL_CloseIO(src); return nullptr; }
    SDL_SeekIO(src, 0, SDL_IO_SEEK_SET);
    size_t got = SDL_ReadIO(src, buf, (size_t)size);
    if (closeio) SDL_CloseIO(src);
    if ((Sint64)got != size) { std::free(buf); return nullptr; }

    SDL_Surface* s = nullptr;
    if (size > 12 && std::memcmp(buf, IMG_MAGIC, 8) == 0) {
        // KYSIMG1: u16 w, u16 h, u8 has_alpha, then RGB565 (w*h*2) + [alpha (w*h)]
        int w = buf[8] | (buf[9] << 8), h = buf[10] | (buf[11] << 8);
        int has_a = buf[12];
        s = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_RGBA8888);
        if (s) {
            uint8_t* p = (uint8_t*)s->pixels;
            const uint8_t* q = buf + 13;
            uint8_t* a = (uint8_t*)(q + (size_t)w * h * 2);
            for (int i = 0; i < w * h; i++) {
                uint16_t c = (uint16_t)(q[i * 2] | (q[i * 2 + 1] << 8));
                int r = ((c >> 11) & 31) * 255 / 31;
                int g = ((c >> 5) & 63) * 255 / 63;
                int b = (c & 31) * 255 / 31;
                uint8_t* o = p + i * 4;
                o[0] = has_a ? a[i] : 255; o[1] = (uint8_t)b; o[2] = (uint8_t)g; o[3] = (uint8_t)r;
            }
        }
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
    if (!file) return nullptr;
    std::FILE* f = std::fopen(file, "rb");
    if (!f) return nullptr;
    std::fseek(f, 0, SEEK_END);
    long size = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (size <= 0) { std::fclose(f); return nullptr; }
    // KYSIMG1 raw path: don't buffer the whole file, read fields directly.
    char magic[8];
    if (size > 13 && std::fread(magic, 1, 8, f) == 8 && std::memcmp(magic, IMG_MAGIC, 8) == 0) {
        uint16_t w = 0, h = 0; uint8_t has_a = 0;
        std::fread(&w, 2, 1, f); std::fread(&h, 2, 1, f); std::fread(&has_a, 1, 1, f);
        SDL_Surface* s = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_RGBA8888);
        if (!s) { std::fclose(f); return nullptr; }
        size_t n = (size_t)w * h;
        uint16_t* rgb = (uint16_t*)std::malloc(n * 2);
        if (!rgb) { SDL_DestroySurface(s); std::fclose(f); return nullptr; }
        bool ok = std::fread(rgb, 2, n, f) == n;
        uint8_t* a = nullptr;
        if (ok && has_a) {
            a = (uint8_t*)std::malloc(n);
            if (a) ok = std::fread(a, 1, n, f) == n;
        }
        std::fclose(f);
        if (!ok) { std::free(rgb); std::free(a); SDL_DestroySurface(s); return nullptr; }
        uint8_t* p = (uint8_t*)s->pixels;
        for (size_t i = 0; i < n; i++) {
            int r, g, b; unpack565(rgb[i], r, g, b);
            uint8_t* o = p + i * 4;
            o[0] = a ? a[i] : 255; o[1] = (uint8_t)b; o[2] = (uint8_t)g; o[3] = (uint8_t)r;
        }
        std::free(rgb); std::free(a);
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
