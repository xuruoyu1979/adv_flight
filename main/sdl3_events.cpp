// Window, properties, IO streams, events and keyboard state for the compat layer.
#include "sdl3_internal.h"
#include "platform.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <deque>
#include <unordered_map>
#include <string>
#include <vector>

// ---------------------------------------------------------------------------
// Window
// ---------------------------------------------------------------------------
SDL_Window* SDL_CreateWindowWithProperties(SDL_PropertiesID props)
{
    int w = (int)SDL_GetNumberProperty(props, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, 1280);
    int h = (int)SDL_GetNumberProperty(props, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, 720);
    g_window.w = w;
    g_window.h = h;
    g_window.flags = 0;
    g_scale = (float)PANEL_W / (float)w;
    return (SDL_Window*)&g_window;
}
void SDL_DestroyWindow(SDL_Window* w) { (void)w; }
bool SDL_GetWindowSize(SDL_Window* w, int* width, int* height)
{ if (width) *width = w ? KWN(w)->w : 0; if (height) *height = w ? KWN(w)->h : 0; return true; }
bool SDL_GetWindowMaximumSize(SDL_Window* w, int* width, int* height)
{ return SDL_GetWindowSize(w, width, height); }
bool SDL_SetWindowSize(SDL_Window* w, int width, int height) { if (w) { KWN(w)->w = width; KWN(w)->h = height; } return true; }
bool SDL_SetWindowPosition(SDL_Window* w, int x, int y) { (void)w; (void)x; (void)y; return true; }
bool SDL_GetWindowPosition(SDL_Window* w, int* x, int* y) { (void)w; if (x) *x = 0; if (y) *y = 0; return true; }
bool SDL_SetWindowTitle(SDL_Window* w, const char* title) { if (w && title) KWN(w)->title = title; return true; }
bool SDL_ShowWindow(SDL_Window* w) { (void)w; return true; }
bool SDL_RaiseWindow(SDL_Window* w) { (void)w; return true; }
bool SDL_MaximizeWindow(SDL_Window* w) { (void)w; return true; }
bool SDL_RestoreWindow(SDL_Window* w) { (void)w; return true; }
bool SDL_SetWindowFullscreen(SDL_Window* w, bool fs) { (void)w; (void)fs; return true; }
SDL_WindowFlags SDL_GetWindowFlags(SDL_Window* w) { return w ? KWN(w)->flags : 0; }
SDL_Window* SDL_GetKeyboardFocus(void) { return (SDL_Window*)&g_window; }
SDL_Window* SDL_GetMouseFocus(void) { return (SDL_Window*)&g_window; }
bool SDL_ShowCursor(void) { return true; }
bool SDL_HideCursor(void) { return true; }
bool SDL_CursorVisible(void) { return false; }
void SDL_WarpMouseInWindow(SDL_Window* w, float x, float y) { (void)w; (void)x; (void)y; }
bool SDL_StartTextInput(SDL_Window* w) { (void)w; return true; }
bool SDL_StopTextInput(SDL_Window* w) { (void)w; return true; }
bool SDL_SetTextInputArea(SDL_Window* w, const SDL_Rect* r, int cursor) { (void)w; (void)r; (void)cursor; return true; }
SDL_MouseButtonFlags SDL_GetGlobalMouseState(float* x, float* y) { if (x) *x = 0; if (y) *y = 0; return 0; }
SDL_MouseButtonFlags SDL_GetMouseState(float* x, float* y) { if (x) *x = 0; if (y) *y = 0; return 0; }
bool SDL_GetDisplayBounds(SDL_DisplayID id, SDL_Rect* rect) { (void)id; if (rect) *rect = { 0, 0, g_window.w, g_window.h }; return true; }
SDL_DisplayID SDL_GetPrimaryDisplay(void) { return 1; }
SDL_TouchID* SDL_GetTouchDevices(int* num) { if (num) *num = 0; return nullptr; }
SDL_Finger** SDL_GetTouchFingers(SDL_TouchID id, int* num) { (void)id; if (num) *num = 0; return nullptr; }
SDL_JoystickID* SDL_GetJoysticks(int* num) { if (num) *num = 0; return nullptr; }
const char* SDL_GetGamepadName(SDL_Gamepad* g) { (void)g; return ""; }
bool SDL_GamepadConnected(SDL_Gamepad* g) { (void)g; return false; }
SDL_Gamepad* SDL_OpenGamepad(SDL_JoystickID id) { (void)id; return nullptr; }
void SDL_CloseGamepad(SDL_Gamepad* g) { (void)g; }
bool SDL_GetGamepadButton(SDL_Gamepad* g, SDL_GamepadButton b) { (void)g; (void)b; return false; }
Sint16 SDL_GetGamepadAxis(SDL_Gamepad* g, SDL_GamepadAxis a) { (void)g; (void)a; return 0; }
bool SDL_RumbleGamepad(SDL_Gamepad* g, Uint16 l, Uint16 r, Uint32 ms) { (void)g; (void)l; (void)r; (void)ms; return true; }
bool SDL_ShowMessageBox(const SDL_MessageBoxData* d, int* id) { (void)d; if (id) *id = 0; return true; }

// ---------------------------------------------------------------------------
// Properties (simple map per ID)
// ---------------------------------------------------------------------------
struct PropMap { std::string s; void* p = nullptr; int64_t n = 0; float f = 0; bool b = false; int kind = 0; };
static std::vector<std::pair<SDL_PropertiesID, std::unordered_map<std::string, PropMap>>> g_props;
static SDL_PropertiesID g_next_prop = 1;

SDL_PropertiesID SDL_CreateProperties(void) { return g_next_prop++; }
void SDL_DestroyProperties(SDL_PropertiesID id)
{
    for (auto it = g_props.begin(); it != g_props.end(); ++it)
        if (it->first == id) { g_props.erase(it); break; }
}
static PropMap* prop_get(SDL_PropertiesID id, const char* name, bool create)
{
    for (auto& kv : g_props) if (kv.first == id) {
        if (create) return &kv.second[name];
        auto it = kv.second.find(name);
        return it == kv.second.end() ? nullptr : &it->second;
    }
    if (!create) return nullptr;
    g_props.emplace_back(id, std::unordered_map<std::string, PropMap>());
    return &g_props.back().second[name];
}
bool SDL_SetPointerProperty(SDL_PropertiesID id, const char* name, void* v)
{ PropMap* m = prop_get(id, name, true); m->p = v; m->kind = 1; return true; }
bool SDL_SetStringProperty(SDL_PropertiesID id, const char* name, const char* v)
{ PropMap* m = prop_get(id, name, true); m->s = v ? v : ""; m->kind = 2; return true; }
bool SDL_SetNumberProperty(SDL_PropertiesID id, const char* name, int64_t v)
{ PropMap* m = prop_get(id, name, true); m->n = v; m->kind = 3; return true; }
bool SDL_SetFloatProperty(SDL_PropertiesID id, const char* name, float v)
{ PropMap* m = prop_get(id, name, true); m->f = v; m->kind = 4; return true; }
bool SDL_SetBooleanProperty(SDL_PropertiesID id, const char* name, bool v)
{ PropMap* m = prop_get(id, name, true); m->b = v; m->kind = 5; return true; }
void* SDL_GetPointerProperty(SDL_PropertiesID id, const char* name, void* def)
{ PropMap* m = prop_get(id, name, false); return m ? m->p : def; }
const char* SDL_GetStringProperty(SDL_PropertiesID id, const char* name, const char* def)
{ PropMap* m = prop_get(id, name, false); return m ? m->s.c_str() : def; }
int64_t SDL_GetNumberProperty(SDL_PropertiesID id, const char* name, int64_t def)
{ PropMap* m = prop_get(id, name, false); return m ? m->n : def; }
float SDL_GetFloatProperty(SDL_PropertiesID id, const char* name, float def)
{ PropMap* m = prop_get(id, name, false); return m ? m->f : def; }
bool SDL_GetBooleanProperty(SDL_PropertiesID id, const char* name, bool def)
{ PropMap* m = prop_get(id, name, false); return m ? m->b : def; }

// ---------------------------------------------------------------------------
// IOStream (FILE-backed / const-memory)
// ---------------------------------------------------------------------------
SDL_IOStream* SDL_IOFromFile(const char* file, const char* mode)
{
    FILE* f = std::fopen(file, mode ? mode : "rb");
    if (!f) { set_error("open failed"); return nullptr; }
    auto* s = new KyIOStream(); s->f = f;
    return (SDL_IOStream*)s;
}
SDL_IOStream* SDL_IOFromConstMem(const void* mem, size_t size)
{
    auto* s = new KyIOStream(); s->mem = (const uint8_t*)mem; s->mem_len = size; s->mem_pos = 0;
    return (SDL_IOStream*)s;
}
SDL_IOStream* SDL_IOFromDynamicMem(void)
{
    auto* s = new KyIOStream(); s->dyn = new std::vector<uint8_t>(); s->is_dyn = true;
    return (SDL_IOStream*)s;
}
bool SDL_CloseIO(SDL_IOStream* s)
{
    if (!s) return false;
    KyIOStream* k = KIO(s);
    if (k->f) std::fclose((FILE*)k->f);
    delete k->dyn;
    delete k;
    return true;
}
Sint64 SDL_GetIOSize(SDL_IOStream* s)
{
    if (!s) return -1;
    KyIOStream* k = KIO(s);
    if (k->f) { long p = ftell((FILE*)k->f); fseek((FILE*)k->f, 0, SEEK_END); long e = ftell((FILE*)k->f); fseek((FILE*)k->f, p, SEEK_SET); return e; }
    if (k->is_dyn) return (Sint64)k->dyn->size();
    return (Sint64)k->mem_len;
}
size_t SDL_ReadIO(SDL_IOStream* s, void* ptr, size_t size)
{
    if (!s) return 0;
    KyIOStream* k = KIO(s);
    if (k->f) return std::fread(ptr, 1, size, (FILE*)k->f);
    if (k->is_dyn) {
        size_t n = std::min(size, k->dyn->size() - k->mem_pos);
        if (n) std::memcpy(ptr, k->dyn->data() + k->mem_pos, n);
        k->mem_pos += n; return n;
    }
    if (!k->mem) return 0;
    size_t n = std::min(size, k->mem_len - k->mem_pos);
    if (n) std::memcpy(ptr, k->mem + k->mem_pos, n);
    k->mem_pos += n;
    return n;
}
size_t SDL_WriteIO(SDL_IOStream* s, const void* ptr, size_t size)
{
    if (!s) return 0;
    KyIOStream* k = KIO(s);
    if (k->f) return std::fwrite(ptr, 1, size, (FILE*)k->f);
    if (k->is_dyn) {
        k->dyn->insert(k->dyn->end(), (const uint8_t*)ptr, (const uint8_t*)ptr + size);
        k->mem_pos = k->dyn->size(); return size;
    }
    return 0;
}
Sint64 SDL_SeekIO(SDL_IOStream* s, Sint64 offset, SDL_IOWhence whence)
{
    if (!s) return -1;
    KyIOStream* k = KIO(s);
    if (k->f) { int w = whence == SDL_IO_SEEK_SET ? SEEK_SET : (whence == SDL_IO_SEEK_CUR ? SEEK_CUR : SEEK_END); return fseek((FILE*)k->f, (long)offset, w) == 0 ? 0 : -1; }
    size_t base = whence == SDL_IO_SEEK_SET ? 0 : (whence == SDL_IO_SEEK_CUR ? k->mem_pos : (k->is_dyn ? k->dyn->size() : k->mem_len));
    k->mem_pos = (size_t)((int64_t)base + offset);
    return (Sint64)k->mem_pos;
}
Sint64 SDL_TellIO(SDL_IOStream* s)
{
    if (!s) return -1;
    KyIOStream* k = KIO(s);
    if (k->f) return ftell((FILE*)k->f);
    return (Sint64)k->mem_pos;
}
SDL_PropertiesID SDL_GetIOProperties(SDL_IOStream* s) { (void)s; return 0; }
const void* SDL_GetPointerProperty_dummy(void) { return nullptr; }
