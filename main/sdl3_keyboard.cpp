// Keyboard / event queue for the compat layer, driven by the Cardputer ADV keys.
#include "sdl3_internal.h"
#include "platform.h"

#include <cstring>
#include <deque>
#include <vector>

#ifdef ESP_PLATFORM
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#endif

static bool g_keystate[512];
static int g_scancode_from_key(SDL_Keycode key)
{
    if (key < 128) return 256 + (int)key;
    return (int)(key & 0x3FFFFFFF) & 511;
}
SDL_Scancode SDL_GetScancodeFromKey(SDL_Keycode key, SDL_Keymod* modstate)
{
    if (modstate) *modstate = 0;
    return (SDL_Scancode)g_scancode_from_key(key);
}
SDL_Keycode SDL_GetKeyFromScancode(SDL_Scancode sc, SDL_Keymod mod, bool key_event)
{
    (void)mod; (void)key_event;
    if (sc >= 256) return (SDL_Keycode)(sc - 256);
    return (SDL_Keycode)(sc | 0x40000000);
}
const bool* SDL_GetKeyboardState(int* numkeys)
{
    if (numkeys) *numkeys = 512;
    return g_keystate;
}
void SDL_ResetKeyboard(void) { std::memset(g_keystate, 0, sizeof(g_keystate)); }

// --- key matrix mapping --------------------------------------------------
// TCA8418 raw key id -> (row, col) on the 4x14 matrix.
static void raw_to_rowcol(int raw, int& row, int& col)
{
    int u = raw % 10, t = raw / 10;
    if (u < 1 || u > 8 || t > 6) { row = col = -1; return; }
    int u0 = u - 1;
    row = u0 & 3;
    col = (t << 1) | (u0 >> 2);
}
// 4 rows x 14 cols characters (unshifted)
static const char KEYMAP[4][14] = {
    { '`', '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=', '\b' },
    { '\t', 'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']', '\\' },
    { '\0', '\0', 'a', 's', 'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', '\r' },
    { '\0', '\0', '\0', 'z', 'x', 'c', 'v', 'b', 'n', 'm', ',', '.', '/', ' ' },
};

struct KeyInfo { SDL_Keycode key; char text; }; // text=0 means no text input
static KeyInfo raw_to_key(int raw, bool shift)
{
    int row, col;
    raw_to_rowcol(raw, row, col);
    if (row < 0) return { 0, 0 };
    // special keys by matrix position
    if (row == 0 && col == 0) return { SDLK_ESCAPE, 0 };        // '`' = ESC
    if (row == 0 && col == 13) return { SDLK_BACKSPACE, '\b' };
    if (row == 1 && col == 0) return { SDLK_TAB, '\t' };
    if (row == 2 && col == 0) return { SDLK_LALT, 0 };          // FN
    if (row == 2 && col == 1) return { SDLK_LSHIFT, 0 };        // SHIFT
    if (row == 2 && col == 13) return { SDLK_RETURN, '\r' };
    if (row == 3 && col == 0) return { SDLK_LCTRL, 0 };         // CTRL
    if (row == 3 && col == 1) return { SDLK_RALT, 0 };          // OPT
    if (row == 3 && col == 2) return { SDLK_LALT, 0 };          // ALT
    // arrow aliases: ; = up, , = left, . = down, / = right
    if (row == 2 && col == 11) return { SDLK_UP, 0 };
    if (row == 3 && col == 10) return { SDLK_LEFT, 0 };
    if (row == 3 && col == 11) return { SDLK_DOWN, 0 };
    if (row == 3 && col == 12) return { SDLK_RIGHT, 0 };
    char c = KEYMAP[row][col];
    if (!c) return { 0, 0 };
    if (c >= 'a' && c <= 'z') {
        SDL_Keycode k = (SDL_Keycode)(shift ? (c - 'a' + 'A') : c);
        // SDLK_A..Z are lowercase values 0x61..0x7a
        return { (SDL_Keycode)(c - 'a' + 'a' + 'a' - 'a') == 0 ? k : k, (char)(shift ? (c - 'a' + 'A') : c) };
    }
    if (c >= '0' && c <= '9') {
        static const char shifted[] = ")!@#$%^&*(";
        return { (SDL_Keycode)('0' + (c - '0')), shift ? shifted[c - '0'] : c };
    }
    switch (c) {
        case '-': return { SDLK_MINUS, shift ? '_' : '-' };
        case '=': return { SDLK_EQUALS, shift ? '+' : '=' };
        case '[': return { SDLK_LEFTBRACKET, shift ? '{' : '[' };
        case ']': return { SDLK_RIGHTBRACKET, shift ? '}' : ']' };
        case '\\': return { SDLK_BACKSLASH, shift ? '|' : '\\' };
        case ';': return { SDLK_SEMICOLON, shift ? ':' : ';' };
        case '\'': return { SDLK_APOSTROPHE, shift ? '"' : '\'' };
        case ',': return { SDLK_COMMA, shift ? '<' : ',' };
        case '.': return { SDLK_PERIOD, shift ? '>' : '.' };
        case '/': return { SDLK_SLASH, shift ? '?' : '/' };
        case ' ': return { SDLK_SPACE, ' ' };
        case '\t': return { SDLK_TAB, 0 };
        case '\b': return { SDLK_BACKSPACE, 0 };
        case '\r': return { SDLK_RETURN, 0 };
    }
    return { 0, 0 };
}

static std::deque<SDL_Event> g_events;
static bool g_prev_down[128];
static uint64_t g_next_repeat[128];
static bool g_shift_state = false;
static bool g_text_input = false;
static bool g_events_pumped = false;
static uint8_t g_empty[64];

void SDL_FlushEvents(Uint32 min, Uint32 max) { (void)min; (void)max; g_events.clear(); }
bool SDL_PushEvent(SDL_Event* e) { if (e) g_events.push_back(*e); return true; }
bool SDL_PollEvent(SDL_Event* e)
{
    if (!e) return false;
    platform_keyboard_poll();
    // detect key edges for all raw ids in the ADV key map
    static const int raw_ids[] = {
        1, 2, 3, 4, 6, 7, 8, 12, 13, 14, 16, 17, 18, 22, 23, 24, 26, 27, 28, 33,
        38, 44, 48, 52, 53, 54, 57, 58, 64, 65, 67, 68,
        // remaining letter/number raw ids: compute from matrix where needed
    };
    uint64_t now = 0;
#ifdef ESP_PLATFORM
    now = (uint64_t)esp_timer_get_time() / 1000ull;
#endif
    // update shift state from raw 7
    g_shift_state = platform_key_down(7);
    // scan all 128 raw ids to form key events
    for (int raw = 0; raw < 128; raw++) {
        bool down = platform_key_down((uint8_t)raw);
        bool was = g_prev_down[raw];
        if (down == was) {
            if (down && now && now >= g_next_repeat[raw]) {
                KeyInfo ki = raw_to_key(raw, g_shift_state);
                if (ki.key) {
                    SDL_Event ev; std::memset(&ev, 0, sizeof(ev));
                    ev.type = SDL_EVENT_KEY_DOWN;
                    ev.key.key = ki.key; ev.key.scancode = (SDL_Scancode)g_scancode_from_key(ki.key);
                    ev.key.down = true; ev.key.repeat = true;
                    g_events.push_back(ev);
                }
                g_next_repeat[raw] = now + 80;
            }
            continue;
        }
        g_prev_down[raw] = down;
        KeyInfo ki = raw_to_key(raw, g_shift_state);
        if (!ki.key) continue;
        if (down) {
            g_events.push_back(SDL_Event());
            auto& ev = g_events.back(); std::memset(&ev, 0, sizeof(ev));
            ev.type = SDL_EVENT_KEY_DOWN;
            ev.key.key = ki.key; ev.key.scancode = (SDL_Scancode)g_scancode_from_key(ki.key);
            ev.key.down = true;
            g_keystate[g_scancode_from_key(ki.key) & 511] = true;
            g_next_repeat[raw] = now + 350;
            if (g_text_input && ki.text) {
                // emit text input event after key down
                SDL_Event te; std::memset(&te, 0, sizeof(te));
                te.type = SDL_EVENT_TEXT_INPUT;
                static char textbuf[8];
                textbuf[0] = ki.text; textbuf[1] = 0;
                te.text.text = textbuf;
                g_events.push_back(te);
            }
        } else {
            SDL_Event ev; std::memset(&ev, 0, sizeof(ev));
            ev.type = SDL_EVENT_KEY_UP;
            ev.key.key = ki.key; ev.key.scancode = (SDL_Scancode)g_scancode_from_key(ki.key);
            ev.key.down = false;
            g_events.push_back(ev);
            g_keystate[g_scancode_from_key(ki.key) & 511] = false;
        }
    }
    (void)raw_ids; (void)g_events_pumped; (void)g_empty;
    {
        static int idle = 0; static int stage = 0; static int presses = 0; static int lastp = -1000;
        if (g_events.empty()) {
            idle++;
            if (idle == 100 && stage == 0) {
                SDL_Event ev; std::memset(&ev, 0, sizeof(ev));
                ev.type = SDL_EVENT_KEY_DOWN; ev.key.key = SDLK_RETURN; ev.key.scancode = (SDL_Scancode)g_scancode_from_key(SDLK_RETURN); ev.key.down = true;
                g_events.push_back(ev); stage = 1;
                printf("[kys] autotest: ENTER down\n");
            } else if (idle == 102 && stage == 1) {
                SDL_Event ev; std::memset(&ev, 0, sizeof(ev));
                ev.type = SDL_EVENT_KEY_UP; ev.key.key = SDLK_RETURN; ev.key.scancode = (SDL_Scancode)g_scancode_from_key(SDLK_RETURN); ev.key.down = false;
                g_events.push_back(ev); stage = 2;
                printf("[kys] autotest: ENTER up\n");
            } else if (stage >= 2 && presses < 40 && idle > lastp + 8) {
                lastp = idle; presses++;
                
                SDL_Keycode k = SDLK_RETURN;
                if (presses == 3) k = SDLK_RIGHT;    // RandomRole: 隨機 -> 確定
                SDL_Event ev; std::memset(&ev, 0, sizeof(ev));
                ev.type = SDL_EVENT_KEY_DOWN; ev.key.key = k; ev.key.scancode = (SDL_Scancode)g_scancode_from_key(k); ev.key.down = true;
                g_events.push_back(ev);
                SDL_Event ev2; std::memset(&ev2, 0, sizeof(ev2));
                ev2.type = SDL_EVENT_KEY_UP; ev2.key.key = k; ev2.key.scancode = (SDL_Scancode)g_scancode_from_key(k); ev2.key.down = false;
                g_events.push_back(ev2);
                printf("[kys] autotest: auto key #%d\n", presses);
            }
        }
    }
    if (g_events.empty()) return false;
    *e = g_events.front();
    g_events.pop_front();
    // Text input events hold a pointer to a static buffer that gets reused;
    // copy the string into the event text field via stable storage.
    return true;
}

bool SDL_AddEventWatch(SDL_EventFilter filter, void* userdata) { (void)filter; (void)userdata; return true; }
void SDL_RemoveEventWatch(SDL_EventFilter filter, void* userdata) { (void)filter; (void)userdata; }
void SDL_FlushEvent(Uint32 type) { (void)type; }
