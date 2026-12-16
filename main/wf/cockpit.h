// Ported from sprite-stack-kit examples/starter/src/cockpit.js
#pragma once
#include "kit.h"
#include "camera.h"
#include "world.h"

static constexpr int CK_MARGIN = 4;
static constexpr float CK_MAP_REACH = 5.0f;
static constexpr float CK_RADAR_REACH = 10.0f;

static inline uint32_t ckRgb(int r, int g, int b) { return rgb(r, g, b); }

struct CkColors {
    uint32_t BLACK = ckRgb(0, 0, 0);
    uint32_t WHITE = ckRgb(244, 248, 255);
    uint32_t DARK = ckRgb(17, 21, 33);
    uint32_t LOW = ckRgb(40, 48, 68);
    uint32_t MID = ckRgb(66, 78, 104);
    uint32_t LIGHT = ckRgb(122, 138, 168);
    uint32_t HOOD = ckRgb(36, 42, 58);
    uint32_t HOOD_LOW = ckRgb(25, 29, 42);
    uint32_t FACE = ckRgb(54, 62, 82);
    uint32_t FACE_LOW = ckRgb(43, 50, 68);
    uint32_t WELL = ckRgb(9, 13, 20);
    uint32_t MARK = ckRgb(150, 164, 190);
    uint32_t AMBER = ckRgb(255, 188, 66);
    uint32_t HUD = ckRgb(255, 170, 44);
    uint32_t SCREEN[7] = {};
    uint32_t SCREEN_DIM[7] = {};
    uint8_t MAP_TONE[32] = {};
    uint32_t BALL_SKY = ckRgb(86, 160, 230);
    uint32_t BALL_SKY_LOW = ckRgb(150, 206, 246);
    uint32_t BALL_GROUND = ckRgb(138, 88, 54);
    uint32_t BALL_GROUND_HIGH = ckRgb(178, 126, 78);
    uint32_t LAMPS[4][2] = {};
    uint32_t HULL_LOW = ckRgb(255, 96, 84);
    uint32_t SIGHT = ckRgb(130, 255, 160);
    uint32_t RADAR_FOE = ckRgb(255, 86, 96);
    CkColors() {
        const int sc[7][3] = {{5,26,34},{8,46,58},{14,74,84},{26,112,108},{56,156,130},{118,204,160},{210,248,220}};
        for (int i = 0; i < 7; ++i) {
            SCREEN[i] = ckRgb(sc[i][0], sc[i][1], sc[i][2]);
            SCREEN_DIM[i] = mixColor(SCREEN[i], BLACK, 60);
        }
        MAP_TONE[MAT_DEEP] = 0; MAP_TONE[MAT_SEA] = 1; MAP_TONE[MAT_SHALLOW] = 2; MAP_TONE[MAT_SURF] = 2;
        MAP_TONE[MAT_SAND] = 5; MAP_TONE[MAT_GRASS] = 3; MAP_TONE[MAT_GRASS_DARK] = 3; MAP_TONE[MAT_GRASS_LIGHT] = 4;
        MAP_TONE[MAT_TREE] = 3; MAP_TONE[MAT_CROWN] = 4; MAP_TONE[MAT_ROCK] = 5; MAP_TONE[MAT_ROCK_DARK] = 4;
        MAP_TONE[MAT_SNOW] = 6;
        MAP_TONE[MAT_DUNE] = 5; MAP_TONE[MAT_DUNE_DARK] = 4; MAP_TONE[MAT_STEPPE] = 4;
        MAP_TONE[MAT_BORDER] = 6; MAP_TONE[MAT_STREET] = 2; MAP_TONE[MAT_BLOCK] = 4;
        MAP_TONE[MAT_BLOCK_WARM] = 4; MAP_TONE[MAT_BLOCK_COOL] = 4; MAP_TONE[MAT_TOWER] = 6;
        MAP_TONE[MAT_TOWER_DARK] = 5; MAP_TONE[MAT_STEEL] = 6; MAP_TONE[MAT_FOG] = 1;
        LAMPS[0][0] = ckRgb(255, 176, 56); LAMPS[0][1] = ckRgb(74, 52, 26);
        LAMPS[1][0] = ckRgb(255, 78, 64);  LAMPS[1][1] = ckRgb(78, 28, 30);
        LAMPS[2][0] = ckRgb(96, 214, 255); LAMPS[2][1] = ckRgb(24, 56, 74);
        LAMPS[3][0] = ckRgb(110, 236, 120); LAMPS[3][1] = ckRgb(26, 66, 36);
    }
};
static const CkColors CK;
static const char CK_CARDINALS[4] = { 'N', 'E', 'S', 'W' };

static inline uint32_t ckDither(uint32_t a, uint32_t b, float t, int x, int y) {
    return (t * 16.0f > (float)BAYER4[((y & 3) << 2) | (x & 3)]) ? b : a;
}

struct Gauges {
    float speed = 0, altitude = 0, heading = 0, turn = 0, climb = 0, boost = 0, roll = 0, pitch = 0, horizon = 0;
    bool low = false, rolling = false, idle = false;
    float time = 0;
    bool city = false, wraps = false, threat = false;
    int hull = 0, hullMax = 1, score = 0, rails = 0, railsMax = 0;
    float blips[16 * 3] = {};
    int blipCount = 0;
};

struct CkRun { uint16_t y, x0, x1; };
struct CkLayer {
    int width = 0, height = 0;
    std::vector<uint32_t> color;    // paint-time buffer, released after compression
    std::vector<uint8_t> color8;    // palette index per pixel
    std::vector<uint32_t> palette;
    std::vector<CkRun> runs;
    void buildRuns() {
        runs.clear();
        for (int y = 0; y < height; ++y) {
            const uint32_t* row = color.data() + (size_t)y * width;
            int x = 0;
            while (x < width) {
                while (x < width && row[x] == 0) ++x;
                if (x >= width) break;
                int x0 = x;
                while (x < width && row[x] != 0) ++x;
                runs.push_back({(uint16_t)y, (uint16_t)x0, (uint16_t)x});
            }
        }
        compress();
    }
    void compress() {
        size_t n = (size_t)width * height;
        color8.resize(n);
        palette.clear();
        palette.push_back(0);
        for (size_t i = 0; i < n; ++i) {
            uint32_t c = color[i];
            if (c == 0) { color8[i] = 0; continue; }
            int idx = -1;
            for (size_t p = 1; p < palette.size(); ++p)
                if (palette[p] == c) { idx = (int)p; break; }
            if (idx < 0) {
                idx = (int)palette.size();
                if (idx < 256) palette.push_back(c);
                else idx = 255; // unreachable for the cockpit palette
            }
            color8[i] = (uint8_t)idx;
        }
        std::vector<uint32_t>().swap(color);
        std::vector<CkRun>(runs).swap(runs);
    }
};

struct CkPlan {
    int width = 0, height = 0, dash = 0, hood = 0, lip = 0, letters = 1, top = 0;
    float unit = 1;
    struct Rect { int x = 0, y = 0, w = 0, h = 0; };
    struct Circle { int x = 0, y = 0, r = 0, bezel = 0; };
    struct Dial { int x = 0, y = 0, r = 0; };
    struct Lamp { int w = 0, h = 0, y = 0; };
    Rect tape, map, data;
    Circle ball;
    Dial dials[2];
    Lamp lamp;
};

static inline int ckPx(const CkPlan& p, float n) { return imax(1, jsround(n * p.unit)); }
static inline int lampX(const CkPlan& p, int n) { return p.dials[n >> 1].x + ((n & 1) ? 1 : -p.lamp.w - 1); }

static CkPlan ckPlan(int width, int height) {
    CkPlan p;
    p.width = width; p.height = height;
    float d = fminf(height * 0.36f, width * 0.24f);
    d = clampf(d, fminf(24.0f, height * 0.45f), 150.0f);
    p.dash = jsround(d);
    p.unit = (float)p.dash / 86.0f;
    p.hood = ckPx(p, 10);
    p.lip = imax(3, ckPx(p, 8));
    int mid = CK_MARGIN + (width >> 1);
    p.letters = p.unit >= 1.4f ? 2 : 1;
    int bezel = imax(2, ckPx(p, 3));
    p.tape.y = p.lip + 2;
    p.tape.w = ckPx(p, 70) | 1;
    p.tape.h = 5 * p.letters + 4;
    p.tape.x = mid - (p.tape.w >> 1);
    int room = p.hood + p.dash - ckPx(p, 13) - (p.tape.y + p.tape.h + 2);
    int radius = imax(4, imin(ckPx(p, 29), (room >> 1) - bezel));
    p.ball.x = mid;
    p.ball.y = p.tape.y + p.tape.h + 2 + bezel + radius;
    p.ball.r = radius;
    p.ball.bezel = bezel;
    int dialR = imax(3, ckPx(p, 11));
    int dialGap = radius + bezel + ckPx(p, 8) + dialR;
    int dialY = p.ball.y - ckPx(p, 9);
    int screenW = ckPx(p, 72);
    int screenH = ckPx(p, 52);
    int screenGap = dialGap + dialR + ckPx(p, 9);
    int screenY = p.hood + p.lip + ckPx(p, 7);
    p.top = height - p.dash - p.hood;
    p.dials[0] = {mid - dialGap, dialY, dialR};
    p.dials[1] = {mid + dialGap, dialY, dialR};
    p.map = {mid - screenGap - screenW, screenY, screenW, screenH};
    p.data = {mid + screenGap, screenY, screenW, screenH};
    p.lamp = {imax(3, ckPx(p, 6)), imax(2, ckPx(p, 3)), dialY + dialR + ckPx(p, 6)};
    return p;
}

static void ckWell(CkLayer& layer, int x, int y, int w, int h) {
    int W = layer.width, H = layer.height;
    uint32_t* c = layer.color.data();
    pbox(c, W, H, x - 3, y - 3, w + 6, h + 6, CK.MID);
    pbox(c, W, H, x - 3, y - 3, w + 6, 1, CK.LIGHT);
    pbox(c, W, H, x - 3, y - 3, 1, h + 6, CK.LIGHT);
    pbox(c, W, H, x - 3, y + h + 2, w + 6, 1, CK.DARK);
    pbox(c, W, H, x + w + 2, y - 3, 1, h + 6, CK.DARK);
    pbox(c, W, H, x - 1, y - 1, w + 2, h + 2, CK.DARK);
    pbox(c, W, H, x, y, w, h, CK.WELL);
}

static void ckRoundWell(CkLayer& layer, int x, int y, int radius, int rim) {
    int W = layer.width, H = layer.height;
    uint32_t* c = layer.color.data();
    float turn = radius * 0.45f;
    pdiscShade(c, W, H, x, y, radius + rim + 0.4f, [=](int dx, int dy) -> uint32_t {
        return (dx + dy < -turn) ? CK.LIGHT : (dx + dy > turn) ? CK.DARK : CK.MID;
    });
    pdisc(c, W, H, x, y, radius + 1.4f, CK.DARK);
    pdisc(c, W, H, x, y, radius + 0.4f, CK.WELL);
}

static CkLayer ckPaintDash(const CkPlan& p) {
    CkLayer layer;
    layer.width = p.width + CK_MARGIN * 2;
    layer.height = p.hood + p.dash + CK_MARGIN;
    layer.color.assign((size_t)layer.width * layer.height, 0);
    float half = p.width / 2.0f;
    for (int x = 0; x < layer.width; ++x) {
        float t = fabsf((float)x - CK_MARGIN - half) / half;
        float raised = t < 0.36f ? 1.0f : t > 0.54f ? 0.0f : 0.5f + 0.5f * cosf(((t - 0.36f) / 0.18f) * PI_F);
        int top = jsround(p.hood * (1.0f - raised));
        for (int y = top; y < layer.height; ++y) {
            int depth = y - top;
            uint32_t col;
            if (depth == 0) col = CK.LIGHT;
            else if (depth < p.lip) col = ckDither(CK.HOOD, CK.HOOD_LOW, (float)depth / p.lip, x, y);
            else if (depth == p.lip) col = CK.DARK;
            else col = ckDither(CK.FACE, CK.FACE_LOW, (float)(y - p.lip) / layer.height, x, y);
            layer.color[(size_t)y * layer.width + x] = col;
        }
    }
    ckWell(layer, p.map.x, p.map.y, p.map.w, p.map.h);
    ckWell(layer, p.data.x, p.data.y, p.data.w, p.data.h);
    ckWell(layer, p.tape.x, p.tape.y, p.tape.w, p.tape.h);
    ckRoundWell(layer, p.ball.x, p.ball.y, p.ball.r, p.ball.bezel);
    for (int di = 0; di < 2; ++di) {
        const auto& dial = p.dials[di];
        ckRoundWell(layer, dial.x, dial.y, dial.r, 1);
        for (int mark = -2; mark <= 2; ++mark) {
            float angle = mark * 1.05f;
            pdot(layer.color.data(), layer.width, layer.height,
                 jsround(dial.x + sinf(angle) * (dial.r - 1)),
                 jsround(dial.y - cosf(angle) * (dial.r - 1)), mark == 0 ? CK.WHITE : CK.MARK);
        }
    }
    for (int n = 0; n < 4; ++n)
        pbox(layer.color.data(), layer.width, layer.height, lampX(p, n) - 1, p.lamp.y - 1, p.lamp.w + 2, p.lamp.h + 2, CK.DARK);

    int slats = p.map.x - 4 - ckPx(p, 9) - (CK_MARGIN + ckPx(p, 7));
    if (slats >= 6) {
        for (int row = 0; row < 4; ++row) {
            int y = p.map.y + ckPx(p, 4) + row * ckPx(p, 6);
            int xs[2] = { CK_MARGIN + ckPx(p, 7), layer.width - CK_MARGIN - ckPx(p, 7) - slats };
            for (int xi = 0; xi < 2; ++xi) {
                pbox(layer.color.data(), layer.width, layer.height, xs[xi], y, slats, imax(1, ckPx(p, 2)), CK.DARK);
                pbox(layer.color.data(), layer.width, layer.height, xs[xi], y + imax(1, ckPx(p, 2)), slats, 1, CK.MID);
            }
        }
    }
    pbox(layer.color.data(), layer.width, layer.height, 0, p.hood + p.dash - ckPx(p, 7), layer.width, 1, CK.DARK);
    pbox(layer.color.data(), layer.width, layer.height, 0, p.hood + p.dash - ckPx(p, 7) + 1, layer.width, 1, CK.MID);
    layer.buildRuns();
    return layer;
}

static CkLayer ckPaintBow(const CkPlan& p) {
    int width = p.width + CK_MARGIN * 2;
    int glass = imax(1, p.height - p.dash);
    int thick = imax(3, jsround(fminf((float)p.width, (float)p.height) * 0.034f));
    float power = 3.5f;
    float a = p.width * 0.53f;
    float b = fmaxf(1.0f, glass - thick - 1.5f);
    CkLayer layer;
    layer.width = width;
    layer.height = glass;
    layer.color.assign((size_t)width * glass, 0);
    int used = 0;
    for (int y = 0; y < glass; ++y) {
        for (int x = 0; x < width; ++x) {
            float nx = fabsf((float)x - CK_MARGIN - p.width / 2.0f) / a;
            float ny = (float)(glass - y) / b;
            float r = powf(powf(nx, power) + powf(ny, power), 1.0f / power);
            if (r < 1.0f) continue;
            float grow = powf(r, 1.0f - power) * hypotf(powf(nx, power - 1.0f) / a, powf(ny, power - 1.0f) / b);
            float out = (r - 1.0f) / grow;
            float wide = thick * (1.0f + 0.5f * nx * nx);
            if (out >= wide) continue;
            layer.color[(size_t)y * width + x] = out < 1.0f || out >= wide - 1.0f ? CK.DARK : out >= wide - 2.2f ? CK.LIGHT : out < wide * 0.4f ? CK.LOW : CK.MID;
            used = y + 1;
        }
    }
    int spacing = imax(12, jsround(p.width / 13.0f));
    for (int x = CK_MARGIN + (p.width >> 1) % spacing; x < width; x += spacing) {
        int y = 0;
        while (y < glass && layer.color[(size_t)y * width + x] == 0) ++y;
        if (y > glass * 0.12f) continue;
        y += thick >> 1;
        pbox(layer.color.data(), width, layer.height, x, y, 2, 1, CK.DARK);
        pbox(layer.color.data(), width, layer.height, x, y - 1, 2, 1, CK.LIGHT);
    }
    layer.height = used;
    layer.buildRuns();
    return layer;
}

static void ckStamp(Framebuffer& fb, const CkLayer& layer, int left, int top) {
    int fw = fb.width, fh = fb.height;
    const uint32_t* pal = layer.palette.data();
    for (const CkRun& r : layer.runs) {
        int y = top + r.y;
        if (y < 0 || y >= fh) continue;
        int x0 = left + r.x0;
        int x1 = left + r.x1;
        if (x1 <= 0 || x0 >= fw) continue;
        int skip = 0;
        if (x0 < 0) { skip = -x0; x0 = 0; }
        if (x1 > fw) x1 = fw;
        const uint8_t* src = layer.color8.data() + (size_t)r.y * layer.width + r.x0 + skip;
        uint32_t* dst = fb.color.data() + (size_t)y * fw + x0;
        int n = x1 - x0;
        for (int i = 0; i < n; ++i) dst[i] = pal[src[i]];
    }
}

static inline int ckDegrees(float heading) {
    float d = fmodf((heading * 180.0f) / PI_F, 360.0f);
    if (d < 0.0f) d += 360.0f;
    return (int)d;
}

static void ckDrawHud(Framebuffer& fb, const Camera& cam, const Gauges& g, const CkPlan& p) {
    int W = fb.width, H = fb.height;
    uint32_t* c = fb.color.data();
    int cx = (int)cam.cx, cy = (int)cam.cy;
    float cosr = cosf(g.roll), sinr = sinf(g.roll);
    float lens = cam.zoom / cam.persp;
    float reach = (float)imin(p.width, (int)(p.height * 1.2f)) * 0.3f;
    for (int rung = -3; rung <= 3; ++rung) {
        float below = g.horizon - lens * tanf((rung * PI_F) / 18.0f);
        float near = reach * (rung == 0 ? 0.2f : 0.16f);
        float far = reach * (rung == 0 ? 1.0f : 0.42f);
        int tick = rung > 0 ? 3 : -3;
        for (int side = -1; side <= 1; side += 2) {
            float x0 = cx + side * near * cosr + below * sinr;
            float y0 = cy + below * cosr - side * near * sinr;
            float x1 = cx + side * far * cosr + below * sinr;
            float y1 = cy + below * cosr - side * far * sinr;
            pline(c, W, H, x0, y0, x1, y1, CK.HUD);
            if (rung != 0) pline(c, W, H, x1, y1, x1 + tick * sinr, y1 + tick * cosr, CK.HUD);
        }
    }
    if (g.city) {
        int ring = imax(4, jsround(reach * 0.14f));
        for (int n = 0; n < 16; ++n) {
            float a = (n / 16.0f) * PI_F * 2.0f;
            pdot(c, W, H, jsround(cx + sinf(a) * ring), jsround(cy - cosf(a) * ring), CK.SIGHT);
        }
        pdot(c, W, H, cx, cy, CK.SIGHT);
    }
    pline(c, W, H, cx - 10, cy, cx - 4, cy, CK.HUD);
    pline(c, W, H, cx + 4, cy, cx + 10, cy, CK.HUD);
    pline(c, W, H, cx, cy - 8, cx, cy - 4, CK.HUD);
    pdot(c, W, H, cx, cy, CK.HUD);
    int size = p.letters;
    int side = jsround(reach * 1.12f);
    pnumber(c, W, H, cx - side - 11 * size, cy - 2 * size, jsround(g.speed), 3, CK.HUD, size);
    pnumber(c, W, H, cx + side, cy - 2 * size, jsround(g.altitude), 3, CK.HUD, size);
    pnumber(c, W, H, cx - 5 * size, cy - jsround(reach * 0.62f), ckDegrees(g.heading), 3, CK.HUD, size);
}

static inline int ckBlipAt(const Gauges& g, int n, float craftX, float craftY, float cosy, float siny,
                           float reach, int midX, int midY, int w, int h) {
    float dx = g.blips[n * 3] - craftX;
    float dy = g.blips[n * 3 + 1] - craftY;
    if (g.wraps) dx -= (float)WORLD_SIZE * roundf(dx / (float)WORLD_SIZE);
    int px = imin(imax(midX + jsround((dx * cosy + dy * siny) / reach), 1), w - 2);
    int py = imin(imax(midY - jsround((dx * siny - dy * cosy) / reach), 1), h - 2);
    return px * 1024 + py;
}

static inline bool ckOnCraft(int x, int y, int midX, int midY) {
    return (y == midY - 2 && x == midX) || (y == midY - 1 && abs(x - midX) <= 1) || (y == midY && abs(x - midX) <= 2);
}

static inline bool ckOnEnemy(const Gauges& g, int x, int y, bool big, float craftX, float craftY, float cosy, float siny,
                             float reach, int midX, int midY, int w, int h) {
    int size = big ? 2 : 1;
    for (int m = 0; m < g.blipCount; ++m) {
        int kind = (int)g.blips[m * 3 + 2];
        if (kind != 1 && kind != 2) continue;
        int at = ckBlipAt(g, m, craftX, craftY, cosy, siny, reach, midX, midY, w, h);
        int ex = at >> 10, ey = at & 1023;
        if (x >= ex && x < ex + size && y >= ey && y < ey + size) return true;
        if (kind == 2 && x == ex && y == ey - 1) return true;
    }
    return false;
}

static inline int ckFreeSpot(const Gauges& g, int px, int py, bool big, float craftX, float craftY, float cosy, float siny,
                             float reach, int midX, int midY, int w, int h) {
    static const int SPARK_TRIES[14][2] = {
        {0,0},{-1,0},{1,0},{0,1},{0,-1},{-1,1},{1,1},{-1,-1},{1,-1},{-2,0},{2,0},{0,2},{0,-2},
        {0,0}
    };
    for (int t = 0; t < 13; ++t) {
        int x = px + SPARK_TRIES[t][0];
        int y = py + SPARK_TRIES[t][1];
        if (x < 0 || x >= w || y < 0 || y >= h) continue;
        if (ckOnCraft(x, y, midX, midY)) continue;
        if (!ckOnEnemy(g, x, y, big, craftX, craftY, cosy, siny, reach, midX, midY, w, h)) return x * 1024 + y;
    }
    return px * 1024 + py;
}

static void ckDrawMap(Framebuffer& fb, int x0, int y0, int w, int h, const World& world, float craftX, float craftY,
                      float craftYaw, const Gauges& g) {
    int W = fb.width, H = fb.height;
    float siny = sinf(craftYaw), cosy = cosf(craftYaw);
    int midX = w >> 1;
    int midY = jsround(h * 0.62f);
    float reach = ((g.city ? CK_RADAR_REACH : CK_MAP_REACH) * 72.0f) / (float)w;
    float stepXx = reach * cosy, stepXy = reach * siny;
    for (int j = 0; j < h; ++j) {
        int y = y0 + j;
        if (y < 0 || y >= H) continue;
        const uint32_t* tones = (j & 1) ? CK.SCREEN_DIM : CK.SCREEN;
        float back = (j - midY) * reach;
        float wx = craftX - midX * stepXx - back * siny;
        float wy = craftY - midX * stepXy + back * cosy;
        uint32_t* dst = fb.color.data() + (size_t)y * W + x0;
        for (int i = 0; i < w; ++i, wx += stepXx, wy += stepXy) {
            int x = x0 + i;
            if (x < 0 || x >= W) continue;
            int mat = (cellMipAt(world, fastFloor(wx), fastFloor(wy)) >> 6) & 31;
            dst[i] = tones[CK.MAP_TONE[mat]];
        }
    }
    uint32_t* c = fb.color.data();
    int oy = y0 + midY;
    pdot(c, W, H, x0 + midX, oy - 2, CK.WHITE);
    pbox(c, W, H, x0 + midX - 1, oy - 1, 3, 1, CK.WHITE);
    pbox(c, W, H, x0 + midX - 2, oy, 5, 1, CK.WHITE);
    float acrossRoom = (siny > 0 ? midX - 1 : w - 2 - midX) / fmaxf(1e-6f, fabsf(siny));
    float downRoom = (cosy > 0 ? midY - 1 : h - 2 - midY) / fmaxf(1e-6f, fabsf(cosy));
    float edge = fminf(acrossRoom, downRoom);
    pdot(c, W, H, jsround(x0 + midX - siny * edge), jsround(y0 + midY - cosy * edge), CK.AMBER);

    bool big = w >= 40;
    for (int n = 0; n < g.blipCount; ++n) {
        int at = ckBlipAt(g, n, craftX, craftY, cosy, siny, reach, midX, midY, w, h);
        int px = at >> 10;
        int py = at & 1023;
        int kind = (int)g.blips[n * 3 + 2];
        if (kind == 3) {
            if ((((int)(g.time * 10.0f)) & 1) == 0) {
                int spot = ckFreeSpot(g, px, py, big, craftX, craftY, cosy, siny, reach, midX, midY, w, h);
                pdot(c, W, H, x0 + (spot >> 10), y0 + (spot & 1023), CK.WHITE);
            }
        } else if (kind == 4) {
            pdot(c, W, H, x0 + px, y0 + py - 1, CK.AMBER);
            pdot(c, W, H, x0 + px - 1, y0 + py, CK.AMBER);
            pdot(c, W, H, x0 + px + 1, y0 + py, CK.AMBER);
            pdot(c, W, H, x0 + px, y0 + py + 1, CK.AMBER);
        } else {
            pbox(c, W, H, x0 + px, y0 + py, big ? 2 : 1, big ? 2 : 1, CK.RADAR_FOE);
            if (kind == 2 && (((int)(g.time * 6.0f)) & 1) == 0) pdot(c, W, H, x0 + px, y0 + py - 1, CK.WHITE);
        }
    }
}

static void ckDrawBall(Framebuffer& fb, int cx, int cy, int radius, float roll, float pitch) {
    int W = fb.width, H = fb.height;
    uint32_t* c = fb.color.data();
    float cosr = cosf(roll), sinr = sinf(roll);
    float drop = clampf(pitch * radius * 2.2f, -radius * 0.8f, radius * 0.8f);
    float rung = fmaxf(3.0f, radius * 0.3f);
    float rim = (radius + 0.4f) * (radius + 0.4f);
    float shade = (radius - 1.3f) * (radius - 1.3f);
    for (int dy = -radius; dy <= radius; ++dy) {
        int y = cy + dy;
        if (y < 0 || y >= H) continue;
        for (int dx = -radius; dx <= radius; ++dx) {
            float far = (float)(dx * dx + dy * dy);
            int x = cx + dx;
            if (far > rim || x < 0 || x >= W) continue;
            float below = dx * sinr + dy * cosr - drop;
            float along = dx * cosr - dy * sinr;
            int step = jsround(fabsf(below) / rung);
            uint32_t col;
            if (fabsf(fabsf(below) - step * rung) < 0.5f && fabsf(along) < (step == 0 ? radius : (step & 1) ? radius * 0.2f : radius * 0.36f)) col = CK.WHITE;
            else if (below < 0) col = below > -rung ? CK.BALL_SKY_LOW : CK.BALL_SKY;
            else col = below < rung ? CK.BALL_GROUND_HIGH : CK.BALL_GROUND;
            c[(size_t)y * W + x] = far > shade ? mixColor(col, CK.BLACK, 96) : col;
        }
    }
    int wing = imax(2, jsround(radius * 0.3f));
    pbox(c, W, H, cx - wing * 2, cy, wing, 1, CK.AMBER);
    pbox(c, W, H, cx + wing + 1, cy, wing, 1, CK.AMBER);
    pdot(c, W, H, cx, cy, CK.AMBER);
}

static void ckDrawTape(Framebuffer& fb, int x, int y, int w, int h, float heading, int size) {
    int W = fb.width, H = fb.height;
    uint32_t* c = fb.color.data();
    int mid = x + (w >> 1);
    float now = (float)ckDegrees(heading);
    float spacing = 0.62f * size;
    for (int mark = 0; mark < 24; ++mark) {
        float off = mark * 15.0f - now;
        off -= 360.0f * roundf(off / 360.0f);
        int at = jsround(mid + off * spacing);
        if (mark % 6 == 0) {
            int left = at - ((3 * size) >> 1);
            if (left > x && left + 3 * size < x + w) {
                char ch[2] = { CK_CARDINALS[mark / 6], 0 };
                ptext(c, W, H, left, y + 2, ch, CK.SCREEN[6], size);
            }
        } else if (at > x && at < x + w - 1) {
            int tall = (mark % 3 == 0 ? 3 : 2) * size;
            pbox(c, W, H, at, y + h - 1 - tall, 1, tall, CK.SCREEN[4]);
        }
    }
    pdot(c, W, H, mid, y, CK.AMBER);
    pdot(c, W, H, mid, y + h - 1, CK.AMBER);
}

static void ckDrawNeedle(Framebuffer& fb, int x, int y, int radius, float value) {
    float angle = clampf(value, -1.0f, 1.0f) * 2.1f;
    pline(fb.color.data(), fb.width, fb.height, (float)x, (float)y,
          x + sinf(angle) * (radius - 2), y - cosf(angle) * (radius - 2), CK.AMBER);
    pdot(fb.color.data(), fb.width, fb.height, x, y, CK.WHITE);
}

static void ckDrawReadout(Framebuffer& fb, int x, int y, int w, int h, const Gauges& g) {
    int W = fb.width, H = fb.height;
    uint32_t* c = fb.color.data();
    int size = imax(1, (w - 4) / 34);
    int row = 7 * size;
    int left = x + 2 + size;
    int top = y + ((h - 3 * row + 2 * size) >> 1);
    if (g.city) {
        int barX = left + 10 * size;
        int each = imax(1, (x + w - 2 - barX) / imax(1, g.hullMax));
        for (int n = 0; n < g.hullMax; ++n) {
            uint32_t col = n >= g.hull ? CK.SCREEN[1] : (g.hull <= g.hullMax * 0.4f ? CK.HULL_LOW : CK.SCREEN[5]);
            pbox(c, W, H, barX + n * each, top, imax(1, each - 1), 5 * size, col);
        }
        ptext(c, W, H, left, top, "HP", CK.SCREEN[3], size);
        ptext(c, W, H, left, top + row, "PT", CK.SCREEN[3], size);
        pnumber(c, W, H, barX, top + row, g.score, 5, CK.SCREEN[6], size);
        ptext(c, W, H, left, top + row * 2, "MS", CK.SCREEN[3], size);
        for (int n = 0; n < g.railsMax; ++n)
            pbox(c, W, H, barX + n * 4 * size, top + row * 2, 3 * size, 5 * size, n < g.rails ? CK.AMBER : CK.SCREEN[1]);
        return;
    }
    ptext(c, W, H, left, top, "SPD", CK.SCREEN[3], size);
    pnumber(c, W, H, left + 16 * size, top, jsround(g.speed), 3, CK.SCREEN[6], size);
    ptext(c, W, H, left, top + row, "ALT", CK.SCREEN[3], size);
    pnumber(c, W, H, left + 16 * size, top + row, jsround(g.altitude), 3, CK.SCREEN[6], size);
    ptext(c, W, H, left, top + row * 2, "HDG", CK.SCREEN[3], size);
    pnumber(c, W, H, left + 16 * size, top + row * 2, ckDegrees(g.heading), 3, CK.SCREEN[6], size);
    int barX = left + 29 * size;
    int barW = x + w - 2 - barX;
    int lit = jsround(2 + g.boost * 4);
    for (int n = 0; n < 6; ++n) {
        uint32_t tone = n >= lit ? CK.SCREEN[1] : n >= 4 ? CK.AMBER : CK.SCREEN[5];
        pbox(c, W, H, barX, top + 3 * row - 2 * size - (n + 1) * (row >> 1) + 1, barW, (row >> 1) - 1, tone);
    }
}

struct Cockpit {
    bool ready = false;
    CkPlan p;
    CkLayer bow, dash;

    void resize(int width, int height) {
        p = ckPlan(width, height);
        bow = ckPaintBow(p);
        dash = ckPaintDash(p);
        ready = true;
    }

    void draw(Framebuffer& fb, const Camera& cam, const World& world, float craftX, float craftY, float craftYaw,
              const Gauges& g, float arrival) {
        if (!ready) return;
        float a = 1.0f - clampf(arrival, 0.0f, 1.0f);
        float away = a * a * a;
        float sway = -g.turn * 3.0f;
        int shake = g.boost > 0.5f && (((int)(g.time * 30.0f)) & 1) == 1 ? 1 : 0;
        ckStamp(fb, bow, jsround(sway * 0.4f) - CK_MARGIN, -jsround(away * bow.height));
        if (away < 0.002f) ckDrawHud(fb, cam, g, p);
        int left = jsround(sway) - CK_MARGIN;
        int top = p.top + shake + jsround(away * dash.height);
        ckStamp(fb, dash, left, top);
        ckDrawMap(fb, left + p.map.x, top + p.map.y, p.map.w, p.map.h, world, craftX, craftY, craftYaw, g);
        ckDrawReadout(fb, left + p.data.x, top + p.data.y, p.data.w, p.data.h, g);
        ckDrawTape(fb, left + p.tape.x, top + p.tape.y, p.tape.w, p.tape.h, g.heading, p.letters);
        ckDrawBall(fb, left + p.ball.x, top + p.ball.y, p.ball.r, g.roll, g.pitch);
        ckDrawNeedle(fb, left + p.dials[0].x, top + p.dials[0].y, p.dials[0].r, g.turn);
        ckDrawNeedle(fb, left + p.dials[1].x, top + p.dials[1].y, p.dials[1].r, g.climb);
        for (int n = 0; n < 4; ++n) {
            bool on = n == 0 ? g.boost > 0.3f
                    : n == 1 ? ((g.low || g.threat) && (((int)(g.time * 6.0f)) & 1) == 0)
                    : n == 2 ? g.rolling : g.idle;
            pbox(fb.color.data(), fb.width, fb.height, left + lampX(p, n), top + p.lamp.y, p.lamp.w, p.lamp.h, CK.LAMPS[n][on ? 0 : 1]);
        }
    }
};
