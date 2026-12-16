#pragma once
// Minimal SDL3_image compatibility header for adv_kys.
#include "SDL3/SDL.h"

#ifdef __cplusplus
extern "C" {
#endif

SDL_Surface* IMG_Load(const char* file);
SDL_Surface* IMG_Load_IO(SDL_IOStream* src, bool closeio);
SDL_Texture* IMG_LoadTexture(SDL_Renderer* renderer, const char* file);
bool IMG_SavePNG_IO(SDL_Surface* surface, SDL_IOStream* dst, bool closeio);

#ifdef __cplusplus
}
#endif
