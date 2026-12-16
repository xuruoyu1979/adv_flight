// Ported from worldfight/src/hud.js: labels, descent beam, gunsight, dogfight HUD and warnings.
#pragma once
#include "kit.h"
#include "camera.h"
#include "world.h"
#include "dogfight.h"

struct HudDoor { bool active = false; const char* label = ""; };

struct HudState {
    int level = 0;
    const char* name = "";
    HudDoor door;
    float doorX = 0, doorY = 0, time = 0;
    bool over = false, city = false, sightOn = false, canRestart = false;
    float roll = 0, seat = 0, slow = 0;
    float sightX = 0, sightY = 0, sightZ = 0;
    float threatAngle = 0;
    int noteId = 0, noteN = 0;
    float noteAge = 99;
    Fight* fight = nullptr;
};

static inline uint32_t hudRgb(int r, int g, int b) { return rgb(r, g, b); }

struct HudColors {
    uint32_t INK = hudRgb(255, 244, 196);
    uint32_t PLATE = hudRgb(24, 28, 48);
    uint32_t BEAM = hudRgb(255, 222, 96);
    uint32_t BEAM_HOT = hudRgb(255, 250, 220);
    uint32_t HULL_INK = hudRgb(120, 236, 140);
    uint32_t HULL_GONE = hudRgb(96, 44, 60);
    uint32_t HURT = hudRgb(255, 92, 110);
    uint32_t FOE = hudRgb(255, 92, 110);
    uint32_t LOCKING = hudRgb(255, 188, 66);
    uint32_t LOCKED = hudRgb(255, 64, 72);
    uint32_t RAIL = hudRgb(255, 188, 66);
    uint32_t RAIL_EMPTY = hudRgb(74, 62, 50);
    uint32_t SIGHT = hudRgb(130, 255, 160);
    uint32_t RADAR_FOE = hudRgb(255, 86, 96);
};
static const HudColors HC;
static const char* HUD_NOTES[8] = {"", "FIGHTER MODE", "ROCKET MODE", "WAVE", "WAVE CLEAR", "MISSILE DODGED", "ENEMY DOWN", "TURN BACK"};
static constexpr float HUD_NOTE_SECONDS = 1.5f;

static inline bool hudPlace(Camera& cam, const HudState& hud, float x, float y, float z) {
    if (!project(cam, x, y, z)) return false;
    if (hud.roll != 0.0f) {
        float dx = cam.sx - cam.cx, dy = cam.sy - cam.cy;
        float c = cosf(hud.roll), s = sinf(hud.roll);
        cam.sx = cam.cx + dx * c + dy * s;
        cam.sy = cam.cy + dy * c - dx * s;
    }
    return true;
}

static inline void hudBox(Framebuffer& fb, int x, int y, int w, int h, uint32_t col) {
    pbox(fb.color.data(), fb.width, fb.height, x, y, w, h, col);
}
static inline void hudDot(Framebuffer& fb, int x, int y, uint32_t col) {
    pdot(fb.color.data(), fb.width, fb.height, x, y, col);
}
static inline void hudText(Framebuffer& fb, int x, int y, const char* word, uint32_t col, int size = 1) {
    ptext(fb.color.data(), fb.width, fb.height, x, y, word, col, size);
}
static inline void hudLabel(Framebuffer& fb, int x, int y, const char* word, uint32_t col, int size = 1) {
    int len = (int)strlen(word);
    hudBox(fb, x - 2 * size, y - 2 * size, ptextWidth(len, size) + 4 * size, 9 * size, HC.PLATE);
    hudText(fb, x, y, word, col, size);
}
static inline void hudBanner(Framebuffer& fb, int x, int y, const char* word, uint32_t col, int size = 1) {
    int len = (int)strlen(word);
    hudLabel(fb, x - (ptextWidth(len, size) >> 1), y, word, col, size);
}
static inline void hudLine(Framebuffer& fb, float x0, float y0, float x1, float y1, uint32_t col) {
    pline(fb.color.data(), fb.width, fb.height, x0, y0, x1, y1, col);
}

static void hudDrawDoor(Framebuffer& fb, Camera& cam, const World& world, const HudState& hud) {
    if (!hud.door.active) return;
    const char* label = hud.door.label;
    int wide = ptextWidth((int)strlen(label));
    int base = groundAt(world, hud.doorX, hud.doorY);
    bool shown = false;
    if (hudPlace(cam, hud, hud.doorX, hud.doorY, base + 70)) {
        int topX = jsround(cam.sx), topY = jsround(cam.sy);
        if (topX > wide && topX < fb.width - wide && topY > 14 && topY < fb.height - 4 &&
            hudPlace(cam, hud, hud.doorX, hud.doorY, (float)base)) {
            int footX = jsround(cam.sx), footY = jsround(cam.sy);
            int pulse = (int)(hud.time * 24.0f);
            int steps = imax(1, imax(abs(footY - topY), abs(footX - topX)));
            for (int n = 0; n <= steps; ++n) {
                int cx = jsround(topX + ((footX - topX) * n) / (float)steps);
                int y = jsround(topY + ((footY - topY) * n) / (float)steps);
                bool hot = ((n + pulse) & 7) < 2;
                for (int x = cx - 1; x <= cx + 1; ++x) {
                    if (x == cx || BAYER4[((y & 3) << 2) | (x & 3)] < 8) hudDot(fb, x, y, hot ? HC.BEAM_HOT : HC.BEAM);
                }
            }
            hudLabel(fb, topX - (wide >> 1), topY - 9, label, HC.BEAM);
            shown = true;
        }
    }
    if (!shown) {
        float dx = hud.doorX - cam.x, dy = hud.doorY - cam.y;
        float across = dx * cam.cosv + dy * cam.sinv;
        float depth = dx * cam.sinv - dy * cam.cosv;
        float far = hypotf(across, depth);
        if (far == 0) far = 1;
        float rx = fb.width / 2.0f - wide / 2.0f - 8;
        float ry = fb.height / 2.0f - 16;
        float axr = fabsf(across / far), dyr = fabsf(depth / far);
        if (axr < 1e-6f) axr = 1e-6f;
        if (dyr < 1e-6f) dyr = 1e-6f;
        float reach = fminf(rx / axr, ry / dyr);
        int x = jsround(fb.width / 2.0f + (across / far) * reach);
        float yf = fb.height / 2.0f - (depth / far) * reach;
        int y = imin(jsround(yf), hud.seat >= 0.5f ? jsround(fb.height * 0.5f) : fb.height);
        hudLabel(fb, x - (wide >> 1), y - 2, label, HC.BEAM);
        int ax = x + jsround((across / far) * (wide / 2.0f + 5));
        int ay = y + jsround((-depth / far) * 8);
        hudBox(fb, ax - 1, ay - 1, 3, 3, HC.BEAM_HOT);
    }
}

static void drawUnder(Framebuffer& fb, Camera& cam, const World& world, const HudState& hud) {
    int W = fb.width, H = fb.height;
    const Fight& fight = *hud.fight;
    if (hud.slow > 0.02f) {
        int tall = jsround(hud.slow * fb.height * 0.07f);
        for (int y = 0; y < tall; ++y) {
            for (int x = 0; x < W; ++x) {
                if (BAYER4[((y & 3) << 2) | (x & 3)] < 13) {
                    fb.color[y * W + x] = HC.PLATE;
                    fb.color[(H - 1 - y) * W + x] = HC.PLATE;
                }
            }
        }
    }
    if (hud.door.active) hudDrawDoor(fb, cam, world, hud);
    if (!hud.city) return;
    if (fight.hurt < 0.35f) {
        float ink = (1.0f - fight.hurt / 0.35f) * 13.0f;
        int deep = imax(2, jsround(fminf((float)W, (float)H) * 0.04f));
        for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; ++x) {
                int edge = imin(imin(x, y), imin(W - 1 - x, H - 1 - y));
                if (edge >= deep) {
                    if (y >= deep && y < H - deep) x = W - deep - 1;
                    continue;
                }
                if (ink * (1.0f - (float)edge / deep) > (float)BAYER4[((y & 3) << 2) | (x & 3)])
                    fb.color[y * W + x] = HC.HURT;
            }
        }
    }
}

static void hudCorners(Framebuffer& fb, int x, int y, int half, uint32_t col) {
    int arm = imax(2, half >> 1);
    for (int sx = -1; sx <= 1; sx += 2) {
        for (int sy = -1; sy <= 1; sy += 2) {
            hudBox(fb, sx < 0 ? x - half : x + half - arm + 1, y + sy * half, arm, 1, col);
            hudBox(fb, x + sx * half, sy < 0 ? y - half : y + half - arm + 1, 1, arm, col);
        }
    }
}

static void drawFight(Framebuffer& fb, Camera& cam, const HudState& hud) {
    const Fight& fight = *hud.fight;
    int W = fb.width, H = fb.height;
    bool playing = fight.outcome == Outcome::Playing;
    bool blink = (((int)(hud.time * 8.0f)) & 1) == 0;
    bool low = fight.hull <= 2 && playing && blink;
    hudBox(fb, 2, 13, FIGHT.hull * 5 + 3, 7, (fight.hurt < 0.25f || low) ? HC.HURT : HC.PLATE);
    for (int n = 0; n < FIGHT.hull; ++n) hudBox(fb, 4 + n * 5, 15, 4, 3, n < fight.hull ? HC.HULL_INK : HC.HULL_GONE);
    hudLabel(fb, 4, 24, "SCORE", HC.INK);
    hudBox(fb, 26, 22, 23, 9, HC.PLATE);
    pnumber(fb.color.data(), W, H, 28, 24, fight.score, 5, HC.BEAM_HOT);
    hudLabel(fb, 4, 34, "WAVE", HC.INK);
    hudBox(fb, 22, 32, 7 + FIGHT.rails * 4 + 2, 9, HC.PLATE);
    pnumber(fb.color.data(), W, H, 24, 34, fight.wave + 1, 1, HC.BEAM_HOT);
    for (int n = 0; n < FIGHT.rails; ++n) hudBox(fb, 30 + n * 4, 34, 3, 5, n < fight.rails ? HC.RAIL : HC.RAIL_EMPTY);

    if (playing) {
        if (fight.lockOn >= 0 && fight.lockOn < DF_MOST) {
            const Pilot& pilot = fight.pilots[fight.lockOn];
            if (hudPlace(cam, hud, pilot.x, pilot.y, pilot.z)) {
                int x = jsround(cam.sx), y = jsround(cam.sy);
                float closing = 1.0f - fminf(1.0f, fight.lockFor / FIGHT.lockSeconds);
                int half = jsround(fmaxf(5.0f, 9.0f * cam.scale) + closing * 9.0f);
                hudCorners(fb, x, y, half, fight.locked ? HC.LOCKED : HC.LOCKING);
                if (fight.locked && blink && W >= 120) hudText(fb, x - 7, y + half + 3, "LOCK", HC.LOCKED);
            }
        }
        for (int n = 0; n < DF_MOST; ++n) {
            const Pilot& pilot = fight.pilots[n];
            if (pilot.state != 1 || hud.seat >= 0.5f) continue;
            if (project(cam, pilot.x, pilot.y, pilot.z) && cam.sx > 2 && cam.sy > 2 && cam.sx < W - 2 && cam.sy < H - 2) continue;
            float dx = pilot.x - cam.x, dy = pilot.y - cam.y;
            float across = dx * cam.cosv + dy * cam.sinv;
            float depth = dx * cam.sinv - dy * cam.cosv;
            float far = hypotf(across, depth);
            if (far == 0) far = 1;
            float axr = fabsf(across / far), dyr = fabsf(depth / far);
            if (axr < 1e-6f) axr = 1e-6f;
            if (dyr < 1e-6f) dyr = 1e-6f;
            float reach = fminf((W / 2.0f - 4) / axr, (H / 2.0f - 4) / dyr);
            int x = jsround(W / 2.0f + (across / far) * reach);
            int y = jsround(H / 2.0f - (depth / far) * reach);
            hudBox(fb, x - 2, y - 2, 5, 5, HC.PLATE);
            hudBox(fb, x - 1, y - 1, 3, 3, (pilot.attacking && blink) ? HC.BEAM_HOT : HC.FOE);
        }
        int callY = jsround(H * (hud.seat >= 0.5f ? 0.42f : 0.8f));
        if (fight.threatIn < 90) {
            float ring = fminf((float)W, (float)H) * 0.3f;
            int x = jsround(W / 2.0f + sinf(hud.threatAngle) * ring);
            int y = jsround(H / 2.0f - cosf(hud.threatAngle) * ring);
            bool quick = (((int)(hud.time * (fight.threatIn < 1 ? 16.0f : 8.0f))) & 1) == 0;
            hudBox(fb, x - 3, y - 3, 7, 7, HC.PLATE);
            hudBox(fb, x - 2, y - 2, 5, 5, quick ? HC.LOCKED : HC.BEAM_HOT);
            if (W >= 120) {
                if (fight.threatIn < 0.55f) hudBanner(fb, W >> 1, callY, "ROLL!", quick ? HC.BEAM_HOT : HC.LOCKED, W >= 240 ? 2 : 1);
                else if (quick) hudBanner(fb, W >> 1, callY, "MISSILE", HC.LOCKED);
            }
        } else if (fight.counterFor > 0 && blink && W >= 120) {
            hudBanner(fb, W >> 1, callY, "COUNTER!", HC.BEAM_HOT, W >= 240 ? 2 : 1);
        }
    } else {
        bool won = fight.outcome == Outcome::Won;
        const char* word = won ? "YOU WIN" : "SHOT DOWN";
        int size = W >= 200 ? 2 : 1;
        int y = jsround(H * 0.3f);
        hudBanner(fb, W >> 1, y, word, won ? HC.HULL_INK : HC.FOE, size);
        y += 5 * size + 7;
        if (W >= 120) {
            int wide = ptextWidth(17);
            int x = (W - wide) >> 1;
            hudBox(fb, x - 2, y - 2, wide + 4, 9, HC.PLATE);
            hudText(fb, x, y, "PTS", HC.INK);
            pnumber(fb.color.data(), W, H, x + 16, y, fight.score, 5, HC.BEAM_HOT);
            hudText(fb, x + 40, y, "TOP", HC.INK);
            pnumber(fb.color.data(), W, H, x + 56, y, fight.best, 5, HC.BEAM_HOT);
            y += 12;
            if (hud.canRestart) {
                if ((((int)(hud.time * 2.0f)) & 1) == 0) hudBanner(fb, W >> 1, y, "CLICK TO FLY AGAIN", HC.BEAM_HOT);
            }
            hudBanner(fb, W >> 1, y + 11, "UP TO LEAVE", HC.INK);
        }
    }
}

static void drawHud(Framebuffer& fb, Camera& cam, const World& world, const HudState& hud) {
    (void)world;
    hudLabel(fb, 4, 4, hud.name, HC.INK);
    if (hud.door.active && hud.over && (((int)(hud.time * 2.0f)) & 1) == 0)
        hudBanner(fb, fb.width >> 1, 4, "PRESS DOWN", HC.BEAM_HOT);
    if (hud.city) drawFight(fb, cam, hud);
    if (hud.noteId > 0 && hud.noteAge < HUD_NOTE_SECONDS && fb.width >= 90) {
        const char* word = HUD_NOTES[hud.noteId];
        int size = fb.width >= 240 ? 2 : 1;
        int y = hud.seat >= 0.5f ? jsround(fb.height * 0.2f) : fb.height - 6 * size - 8;
        if (hud.noteAge > 0.12f || (((int)(hud.noteAge * 40.0f)) & 1) == 0) {
            if (hud.noteId == 3) {
                int len = (int)strlen(word);
                int wide = ptextWidth(len + 2, size);
                int x = (fb.width - wide) >> 1;
                hudLabel(fb, x, y, word, HC.BEAM_HOT, size);
                hudBox(fb, x + ptextWidth(len, size), y - 2 * size, ptextWidth(2, size) + 2 * size, 9 * size, HC.PLATE);
                pnumber(fb.color.data(), fb.width, fb.height, x + ptextWidth(len + 1, size) + size, y, hud.noteN, 1, HC.BEAM_HOT, size);
            } else {
                hudBanner(fb, fb.width >> 1, y, word, (hud.noteId == 5 || hud.noteId == 6) ? HC.HULL_INK : HC.BEAM_HOT, size);
            }
        }
    }
    if (hud.city && hud.sightOn && hud.seat < 0.5f && hudPlace(cam, hud, hud.sightX, hud.sightY, hud.sightZ)) {
        int x = jsround(cam.sx), y = jsround(cam.sy);
        hudLine(fb, x - 4, y, x - 2, y, HC.SIGHT);
        hudLine(fb, x + 2, y, x + 4, y, HC.SIGHT);
        hudLine(fb, x, y - 4, x, y - 2, HC.SIGHT);
        hudLine(fb, x, y + 2, x, y + 4, HC.SIGHT);
    }
}
