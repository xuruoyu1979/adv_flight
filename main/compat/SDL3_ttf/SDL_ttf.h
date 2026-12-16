#pragma once
// Minimal SDL3_ttf compatibility header for adv_kys.
#include "SDL3/SDL.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct TTF_Font TTF_Font;

int TTF_Init(void);
void TTF_Quit(void);
TTF_Font* TTF_OpenFont(const char* file, float ptsize);
void TTF_CloseFont(TTF_Font* font);
SDL_Surface* TTF_RenderText_Blended(TTF_Font* font, const char* text, size_t length, SDL_Color fg);

#ifdef __cplusplus
}
#endif
