// Minimal software SDL3 compatibility layer for adv_kys on Cardputer ADV.
#include "sdl3_internal.h"
#include "platform.h"

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#include <unordered_map>
#include <vector>

#ifdef ESP_PLATFORM
#include <esp_timer.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#endif

KyWindow g_window;
KyRenderer g_renderer;
KyTexture* g_main_target = nullptr;
float g_scale = PANEL_W / 1280.0f;
// adv_kys: world zoom for the 1:1 smap tiles (1.0 = draw at source size).
float g_world_zoom = 1.0f;
// adv_kys: dx/dy (tile art offsets) scale with TILE_W (TILE_W/72 = 4/3 at
// TILE_W=96) independently of the 1:1 art zoom - they were compensated by
// the old 0.75-asset x4/3 world zoom and must stay at that ratio.
float g_world_dx_scale = 4.0f / 3.0f;
char g_error[256] = "";
static uint64_t g_start_us = 0;

void set_error(const char* msg) { std::snprintf(g_error, sizeof(g_error), "%s", msg ? msg : ""); }

// 8-bit indexed framebuffer/textures with a 256-colour palette (PAL-style):
// indices 0..215 = 6x6x6 RGB cube, 216..255 = 40-step greyscale ramp.
// This keeps the 1 byte/pixel memory of RGB332 but gives far better colour
// fidelity (the old 3-3-2 cube crushed olive greens into yellow etc).
// dark-biased levels: uniform 6-level (0,51,102,...) crushed the LEGEND dark
// red-browns (dark table etc) into black patches. Must match the
// tools/legend2kys.py CUBE / CUBE_THR used to encode the resources.
static const uint8_t kCubeLvl[6] = { 0, 24, 60, 120, 180, 255 };
static inline int cube_idx(int v) { return v < 12 ? 0 : (v < 42 ? 1 : (v < 90 ? 2 : (v < 150 ? 3 : (v < 217 ? 4 : 5)))); }
uint8_t rgb565(int r, int g, int b)
{
    if (r < 0) r = 0; if (r > 255) r = 255;
    if (g < 0) g = 0; if (g > 255) g = 255;
    if (b < 0) b = 0; if (b > 255) b = 255;
    return (uint8_t)(cube_idx(r) * 36 + cube_idx(g) * 6 + cube_idx(b));
}
#ifdef ESP_PLATFORM
static uint8_t g_unpack_r[256], g_unpack_g[256], g_unpack_b[256];
static bool g_unpack_init = false;
#endif
void unpack565(uint8_t c, int& r, int& g, int& b)
{
#ifdef ESP_PLATFORM
    if (!g_unpack_init)
    {
        g_unpack_init = true;
        for (int i = 0; i < 256; i++)
        {
            if (i >= 216) { int v = (i - 216) * 255 / 39; g_unpack_r[i] = g_unpack_g[i] = g_unpack_b[i] = (uint8_t)v; }
            else { g_unpack_r[i] = (uint8_t)kCubeLvl[i / 36]; g_unpack_g[i] = (uint8_t)kCubeLvl[(i / 6) % 6]; g_unpack_b[i] = (uint8_t)kCubeLvl[i % 6]; }
        }
    }
    r = g_unpack_r[c]; g = g_unpack_g[c]; b = g_unpack_b[c];
    return;
#endif
    if (c >= 216) { r = g = b = (c - 216) * 255 / 39; return; }
    r = kCubeLvl[c / 36]; g = kCubeLvl[(c / 6) % 6]; b = kCubeLvl[c % 6];
}

static uint64_t now_us()
{
#ifdef ESP_PLATFORM
    return (uint64_t)esp_timer_get_time();
#else
    return (uint64_t)(SDL_GetPerformanceCounter() * 1000000ull / SDL_GetPerformanceFrequency());
#endif
}

bool SDL_Init(SDL_InitFlags flags) { (void)flags; if (!g_start_us) g_start_us = now_us(); return true; }
void SDL_Quit(void) {}
Uint64 SDL_GetTicks(void) { return (now_us() - g_start_us) / 1000ull; }
double kys_ticks_ms(void) { return (double)(now_us() - g_start_us) / 1000.0; }
void kys_delay_ms(double ms)
{
    if (ms < 0) return;
    if (ms < 1) ms = 1;
#ifdef ESP_PLATFORM
    vTaskDelay((uint32_t)(ms + 0.5) / portTICK_PERIOD_MS + 1);
#endif
}
Uint64 SDL_GetTicksNS(void) { return now_us() - g_start_us; }
void SDL_Delay(Uint32 ms)
{
#ifdef ESP_PLATFORM
    vTaskDelay((ms + 1) / portTICK_PERIOD_MS);
#else
    (void)ms;
#endif
}

void SDL_Log(const char* fmt, ...)
{
    va_list ap; va_start(ap, fmt);
    std::vfprintf(stderr, fmt, ap);
    va_end(ap);
    std::fputc('\n', stderr);
}
const char* SDL_GetError(void) { return g_error; }
bool SDL_ClearError(void) { g_error[0] = 0; return true; }
bool SDL_SetError(const char* fmt, ...)
{
    va_list ap; va_start(ap, fmt);
    std::vsnprintf(g_error, sizeof(g_error), fmt, ap);
    va_end(ap);
    return false;
}

bool SDL_SetHint(const char* name, const char* value) { (void)name; (void)value; return true; }
bool SDL_SetEnvironmentVariable(SDL_Environment* env, const char* name, const char* value, bool overwrite)
{ (void)env; (void)name; (void)value; (void)overwrite; return true; }
int SDL_setenv_unsafe(const char* name, const char* value, int overwrite) { (void)name; (void)value; (void)overwrite; return 0; }
SDL_Environment* SDL_GetEnvironment(void) { return nullptr; }
const char* SDL_GetAndroidExternalStoragePath(void) { return "/sdcard/kys"; }
bool SDL_CreateDirectory(const char* path) { return true; }
void* SDL_malloc(size_t n) { return std::malloc(n); }
void SDL_free(void* p) { std::free(p); }
