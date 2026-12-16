#include "game.h"

#define MARGIN 4
#define MAP_REACH 5

static uint32_t BLACK_C, WHITE_C, DARK_C, LOW_C, MID_C, LIGHT_C, HOOD_C, HOOD_LOW_C, FACE_C,
    FACE_LOW_C, WELL_C, MARK_C, AMBER_C, HUD_C, BALL_SKY_C, BALL_SKY_LOW_C, BALL_GROUND_C,
    BALL_GROUND_HIGH_C;
static uint32_t SCREEN_C[7], SCREEN_DIM_C[7];
static uint8_t MAP_TONE[13];
static uint32_t LAMPS_C[4][2];
static const char* CARDINALS[4] = {"N", "E", "S", "W"};
static bool cockpit_colors_ready = false;

static void cockpit_colors_init(void) {
    if(cockpit_colors_ready) return;
    cockpit_colors_ready = true;
    BLACK_C = rgb(0, 0, 0);
    WHITE_C = rgb(244, 248, 255);
    DARK_C = rgb(17, 21, 33);
    LOW_C = rgb(40, 48, 68);
    MID_C = rgb(66, 78, 104);
    LIGHT_C = rgb(122, 138, 168);
    HOOD_C = rgb(36, 42, 58);
    HOOD_LOW_C = rgb(25, 29, 42);
    FACE_C = rgb(54, 62, 82);
    FACE_LOW_C = rgb(43, 50, 68);
    WELL_C = rgb(9, 13, 20);
    MARK_C = rgb(150, 164, 190);
    AMBER_C = rgb(255, 188, 66);
    HUD_C = rgb(255, 170, 44);
    static const int SCREEN_RGB[7][3] = {
        {5, 26, 34},   {8, 46, 58},   {14, 74, 84},   {26, 112, 108},
        {56, 156, 130}, {118, 204, 160}, {210, 248, 220},
    };
    for(int i = 0; i < 7; i++) {
        SCREEN_C[i] = rgb(SCREEN_RGB[i][0], SCREEN_RGB[i][1], SCREEN_RGB[i][2]);
        SCREEN_DIM_C[i] = mix_color(SCREEN_C[i], BLACK_C, 60);
    }
    MAP_TONE[MAT_DEEP] = 0;
    MAP_TONE[MAT_SEA] = 1;
    MAP_TONE[MAT_SHALLOW] = 2;
    MAP_TONE[MAT_SURF] = 2;
    MAP_TONE[MAT_SAND] = 5;
    MAP_TONE[MAT_GRASS] = 3;
    MAP_TONE[MAT_GRASS_DARK] = 3;
    MAP_TONE[MAT_GRASS_LIGHT] = 4;
    MAP_TONE[MAT_TREE] = 3;
    MAP_TONE[MAT_CROWN] = 4;
    MAP_TONE[MAT_ROCK] = 5;
    MAP_TONE[MAT_ROCK_DARK] = 4;
    MAP_TONE[MAT_SNOW] = 6;
    BALL_SKY_C = rgb(86, 160, 230);
    BALL_SKY_LOW_C = rgb(150, 206, 246);
    BALL_GROUND_C = rgb(138, 88, 54);
    BALL_GROUND_HIGH_C = rgb(178, 126, 78);
    LAMPS_C[0][0] = rgb(255, 176, 56);
    LAMPS_C[0][1] = rgb(74, 52, 26);
    LAMPS_C[1][0] = rgb(255, 78, 64);
    LAMPS_C[1][1] = rgb(78, 28, 30);
    LAMPS_C[2][0] = rgb(96, 214, 255);
    LAMPS_C[2][1] = rgb(24, 56, 74);
    LAMPS_C[3][0] = rgb(110, 236, 120);
    LAMPS_C[3][1] = rgb(26, 66, 36);
}

static inline uint32_t dither_col(uint32_t a, uint32_t b, float t, int x, int y) {
    return (t * 16 > BAYER4[((y & 3) << 2) | (x & 3)]) ? b : a;
}

static inline int lamp_x(const CockpitPlan* p, int n) {
    return p->dials[n >> 1].x + ((n & 1) ? 1 : -p->lamp.w - 1);
}

static void plan_cockpit(CockpitPlan* p, int width, int height) {
    memset(p, 0, sizeof(*p));
    p->width = width;
    p->height = height;
    float dashf = fminf(height * 0.36f, width * 0.24f);
    float lo = fminf(24.0f, height * 0.45f);
    if(dashf < lo) dashf = lo;
    if(dashf > 150) dashf = 150;
    int dash = (int)lroundf(dashf);
    p->dash = dash;
    float unit = dash / 86.0f;
    #define PX(n) ((int)lroundf((n) * unit) < 1 ? 1 : (int)lroundf((n) * unit))
    p->px = 0;
    int hood = PX(10);
    p->hood = hood;
    int lip = PX(8);
    if(lip < 3) lip = 3;
    p->lip = lip;
    int mid = MARGIN + (width >> 1);
    int letters = unit >= 1.4f ? 2 : 1;
    p->letters = letters;
    int bezel = PX(3);
    if(bezel < 2) bezel = 2;
    int tapew = PX(70) | 1;
    p->tape.w = tapew;
    p->tape.h = 5 * letters + 4;
    p->tape.y = lip + 2;
    p->tape.x = mid - (tapew >> 1);
    int room = hood + dash - PX(13) - (p->tape.y + p->tape.h + 2);
    int radius = PX(29);
    int halfroom = (room >> 1) - bezel;
    if(radius > halfroom) radius = halfroom;
    if(radius < 4) radius = 4;
    p->ball.x = mid;
    p->ball.y = p->tape.y + p->tape.h + 2 + bezel + radius;
    p->ball.r = radius;
    p->ball.bezel = bezel;
    int dialR = PX(11);
    if(dialR < 3) dialR = 3;
    int dialGap = radius + bezel + PX(8) + dialR;
    int dialY = p->ball.y - PX(9);
    int screenW = PX(72);
    int screenH = PX(52);
    int screenGap = dialGap + dialR + PX(9);
    int screenY = hood + lip + PX(7);
    p->dials[0].x = mid - dialGap;
    p->dials[0].y = dialY;
    p->dials[0].r = dialR;
    p->dials[1].x = mid + dialGap;
    p->dials[1].y = dialY;
    p->dials[1].r = dialR;
    p->map.x = mid - screenGap - screenW;
    p->map.y = screenY;
    p->map.w = screenW;
    p->map.h = screenH;
    p->data.x = mid + screenGap;
    p->data.y = screenY;
    p->data.w = screenW;
    p->data.h = screenH;
    p->lamp.w = PX(6);
    if(p->lamp.w < 3) p->lamp.w = 3;
    p->lamp.h = PX(3);
    if(p->lamp.h < 2) p->lamp.h = 2;
    p->lamp.y = dialY + dialR + PX(6);
    p->top = height - dash - hood;
    #undef PX
}

static void draw_well(Layer* layer, int x, int y, int w, int h) {
    p_box(layer, x - 3, y - 3, w + 6, h + 6, MID_C);
    p_box(layer, x - 3, y - 3, w + 6, 1, LIGHT_C);
    p_box(layer, x - 3, y - 3, 1, h + 6, LIGHT_C);
    p_box(layer, x - 3, y + h + 2, w + 6, 1, DARK_C);
    p_box(layer, x + w + 2, y - 3, 1, h + 6, DARK_C);
    p_box(layer, x - 1, y - 1, w + 2, h + 2, DARK_C);
    p_box(layer, x, y, w, h, WELL_C);
}

static void draw_round_well(Layer* layer, int x, int y, int radius, int rim) {
    float turn = radius * 0.45f;
    // rim with directional shading: draw ring by ring
    int rr = (int)ceilf(radius + rim + 0.4f);
    for(int dy = -rr; dy <= rr; dy++) {
        for(int dx = -rr; dx <= rr; dx++) {
            float d = sqrtf((float)(dx * dx + dy * dy));
            uint32_t col;
            if(d < radius + 0.4f)
                col = WELL_C;
            else if(d < radius + 1.4f)
                col = DARK_C;
            else if(d <= radius + rim + 0.4f)
                col = (dx + dy < -turn) ? LIGHT_C : (dx + dy > turn ? DARK_C : MID_C);
            else
                continue;
            p_dot(layer, x + dx, y + dy, col);
        }
    }
}

static void paint_dash(Cockpit* c) {
    const CockpitPlan* p = &c->p;
    int width = p->width + MARGIN * 2;
    int height = p->hood + p->dash + MARGIN;
    c->dashW = width;
    c->dashH = height;
    c->dash = calloc((size_t)width * height, sizeof(uint32_t));
    Layer layer = {width, height, c->dash};
    float half = p->width / 2.0f;
    for(int x = 0; x < width; x++) {
        float t = fabsf(x - MARGIN - half) / half;
        float raised = t < 0.36f ? 1 : t > 0.54f ? 0 : 0.5f + 0.5f * cosf(((t - 0.36f) / 0.18f) * PI_F);
        int top = js_round(p->hood * (1 - raised));
        for(int y = top; y < height; y++) {
            int depth = y - top;
            uint32_t col;
            if(depth == 0)
                col = LIGHT_C;
            else if(depth < p->lip)
                col = dither_col(HOOD_C, HOOD_LOW_C, (float)depth / p->lip, x, y);
            else if(depth == p->lip)
                col = DARK_C;
            else
                col = dither_col(FACE_C, FACE_LOW_C, (float)(y - p->lip) / height, x, y);
            layer.color[y * width + x] = col;
        }
    }
    draw_well(&layer, p->map.x, p->map.y, p->map.w, p->map.h);
    draw_well(&layer, p->data.x, p->data.y, p->data.w, p->data.h);
    draw_well(&layer, p->tape.x, p->tape.y, p->tape.w, p->tape.h);
    draw_round_well(&layer, p->ball.x, p->ball.y, p->ball.r, p->ball.bezel);
    for(int d = 0; d < 2; d++) {
        draw_round_well(&layer, p->dials[d].x, p->dials[d].y, p->dials[d].r, 1);
        for(int mark = -2; mark <= 2; mark++) {
            float angle = mark * 1.05f;
            p_dot(&layer, js_round(p->dials[d].x + sinf(angle) * (p->dials[d].r - 1)),
                  js_round(p->dials[d].y - cosf(angle) * (p->dials[d].r - 1)),
                  mark == 0 ? WHITE_C : MARK_C);
        }
    }
    for(int n = 0; n < 4; n++) {
        p_box(&layer, lamp_x(p, n) - 1, p->lamp.y - 1, p->lamp.w + 2, p->lamp.h + 2, DARK_C);
    }
    int px7 = (int)lroundf(7 * ((p->dash) / 86.0f));
    if(px7 < 1) px7 = 1;
    int px9 = (int)lroundf(9 * ((p->dash) / 86.0f));
    if(px9 < 1) px9 = 1;
    int px4 = (int)lroundf(4 * ((p->dash) / 86.0f));
    if(px4 < 1) px4 = 1;
    int px6 = (int)lroundf(6 * ((p->dash) / 86.0f));
    if(px6 < 1) px6 = 1;
    int px2 = (int)lroundf(2 * ((p->dash) / 86.0f));
    if(px2 < 1) px2 = 1;
    int slats = p->map.x - 4 - px9 - (MARGIN + px7);
    if(slats >= 6) {
        for(int row = 0; row < 4; row++) {
            int y = p->map.y + px4 + row * px6;
            int xs[2] = {MARGIN + px7, width - MARGIN - px7 - slats};
            for(int k = 0; k < 2; k++) {
                p_box(&layer, xs[k], y, slats, px2, DARK_C);
                p_box(&layer, xs[k], y + px2, slats, 1, MID_C);
            }
        }
    }
    int px7b = (int)lroundf(7 * ((p->dash) / 86.0f));
    if(px7b < 1) px7b = 1;
    p_box(&layer, 0, p->hood + p->dash - px7b, width, 1, DARK_C);
    p_box(&layer, 0, p->hood + p->dash - px7b + 1, width, 1, MID_C);
}

static void paint_bow(Cockpit* c) {
    const CockpitPlan* p = &c->p;
    int width = p->width + MARGIN * 2;
    int glass = p->height - p->dash;
    if(glass < 1) glass = 1;
    float thickf = fminf((float)p->width, (float)p->height) * 0.034f;
    int thick = (int)lroundf(thickf);
    if(thick < 3) thick = 3;
    float power = 3.5f;
    float a = p->width * 0.53f;
    float b = glass - thick - 1.5f;
    if(b < 1) b = 1;
    c->bowW = width;
    c->bowH = glass;
    c->bow = calloc((size_t)width * glass, sizeof(uint32_t));
    Layer layer = {width, glass, c->bow};
    int used = 0;
    for(int y = 0; y < glass; y++) {
        for(int x = 0; x < width; x++) {
            float nx = fabsf(x - MARGIN - p->width / 2.0f) / a;
            float ny = (glass - y) / b;
            float r = powf(powf(nx, power) + powf(ny, power), 1.0f / power);
            if(r < 1) continue;
            float grow = powf(r, 1 - power) *
                         hypotf(powf(nx, power - 1) / a, powf(ny, power - 1) / b);
            float out = (r - 1) / grow;
            float wide = thick * (1 + 0.5f * nx * nx);
            if(out >= wide) continue;
            uint32_t col = (out < 1 || out >= wide - 1) ? DARK_C
                           : out >= wide - 2.2f     ? LIGHT_C
                           : out < wide * 0.4f      ? LOW_C
                                                    : MID_C;
            layer.color[y * width + x] = col;
            used = y + 1;
        }
    }
    int spacing = (int)lroundf(p->width / 13.0f);
    if(spacing < 12) spacing = 12;
    for(int x = MARGIN + (p->width >> 1) % spacing; x < width; x += spacing) {
        int y = 0;
        while(y < glass && layer.color[y * width + x] == 0) y++;
        if(y > glass * 0.12f) continue;
        y += thick >> 1;
        p_box(&layer, x, y, 2, 1, DARK_C);
        p_box(&layer, x, y - 1, 2, 1, LIGHT_C);
    }
    c->bowH = used > 0 ? used : 1;
}

static void stamp(Fb* fb, const uint32_t* layer, int lw, int lh, int left, int top) {
    int x0 = left > 0 ? left : 0;
    int x1 = left + lw < fb->width ? left + lw : fb->width;
    int y0 = top > 0 ? top : 0;
    int y1 = top + lh < fb->height ? top + lh : fb->height;
    for(int y = y0; y < y1; y++) {
        int from = (y - top) * lw + (x0 - left);
        int to = y * fb->width + x0;
        for(int x = x0; x < x1; x++, from++, to++) {
            uint32_t col = layer[from];
            if(col != 0) fb->color[to] = col;
        }
    }
}

static float degrees_of(float heading) {
    float d = fmodf(heading * 180.0f / PI_F, 360.0f);
    if(d < 0) d += 360.0f;
    return d;
}

static void draw_hud(Fb* fb, const Cam* cam, const Gauges* g, const CockpitPlan* p) {
    Layer to = {fb->width, fb->height, fb->color};
    float cx = cam->cx, cy = cam->cy;
    float cs = cosf(g->roll), sn = sinf(g->roll);
    float lens = cam->zoom / cam->persp;
    float reach = fminf((float)p->width, p->height * 1.2f) * 0.3f;
    for(int rung = -3; rung <= 3; rung++) {
        float below = g->horizon - lens * tanf((rung * PI_F) / 18.0f);
        float near = reach * (rung == 0 ? 0.2f : 0.16f);
        float far = reach * (rung == 0 ? 1.0f : 0.42f);
        int tick = rung > 0 ? 3 : -3;
        for(int side = -1; side <= 1; side += 2) {
            float x0 = cx + side * near * cs + below * sn;
            float y0 = cy + below * cs - side * near * sn;
            float x1 = cx + side * far * cs + below * sn;
            float y1 = cy + below * cs - side * far * sn;
            p_line(&to, x0, y0, x1, y1, HUD_C);
            if(rung != 0) p_line(&to, x1, y1, x1 + tick * sn, y1 + tick * cs, HUD_C);
        }
    }
    p_line(&to, cx - 10, cy, cx - 4, cy, HUD_C);
    p_line(&to, cx + 4, cy, cx + 10, cy, HUD_C);
    p_line(&to, cx, cy - 8, cx, cy - 4, HUD_C);
    p_dot(&to, (int)cx, (int)cy, HUD_C);
    int size = p->letters;
    int side = js_round(reach * 1.12f);
    p_number(&to, (int)cx - side - 11 * size, (int)cy - 2 * size, g->speed, 3, HUD_C, size);
    p_number(&to, (int)cx + side, (int)cy - 2 * size, g->altitude, 3, HUD_C, size);
    p_number(&to, (int)cx - 5 * size, (int)cy - js_round(reach * 0.62f), degrees_of(g->heading),
             3, HUD_C, size);
}

static void draw_map(Fb* fb, int x0, int y0, int w, int h, const World* world, float craftX,
                     float craftY, float craftYaw) {
    int W = fb->width, H = fb->height;
    float sn = sinf(craftYaw), cs = cosf(craftYaw);
    int midX = w >> 1;
    int midY = js_round(h * 0.62f);
    for(int j = 0; j < h; j++) {
        int y = y0 + j;
        if(y < 0 || y >= H) continue;
        const uint32_t* tones = (j & 1) ? SCREEN_DIM_C : SCREEN_C;
        float back = (j - midY) * MAP_REACH;
        for(int i = 0; i < w; i++) {
            int x = x0 + i;
            if(x < 0 || x >= W) continue;
            float right = (i - midX) * MAP_REACH;
            float wx = craftX + right * cs - back * sn;
            float wy = craftY + right * sn + back * cs;
            int gx = (int)floorf(wx);
            int gy = (int)floorf(wy);
            uint8_t mat = (uint8_t)(world_cell(world, gx, gy) >> 8);
            fb->color[y * W + x] = tones[MAP_TONE[mat]];
        }
    }
    Layer to = {fb->width, fb->height, fb->color};
    p_dot(&to, x0 + midX, y0 + midY - 2, WHITE_C);
    p_box(&to, x0 + midX - 1, y0 + midY - 1, 3, 1, WHITE_C);
    p_box(&to, x0 + midX - 2, y0 + midY, 5, 1, WHITE_C);
    float acrossRoom = (float)(sn > 0 ? midX - 1 : w - 2 - midX) /
                       fmaxf(1e-6f, fabsf(sn));
    float downRoom = (float)(cs > 0 ? midY - 1 : h - 2 - midY) / fmaxf(1e-6f, fabsf(cs));
    float edge = fminf(acrossRoom, downRoom);
    p_dot(&to, js_round(x0 + midX - sn * edge), js_round(y0 + midY - cs * edge), AMBER_C);
}

static void draw_ball(Fb* fb, int cx, int cy, int radius, float roll, float pitch) {
    int W = fb->width, H = fb->height;
    float cs = cosf(roll), sn = sinf(roll);
    float drop = clampf(pitch * radius * 2.2f, -radius * 0.8f, radius * 0.8f);
    float rung = radius * 0.3f;
    if(rung < 3) rung = 3;
    float rim = (radius + 0.4f) * (radius + 0.4f);
    float shade = (radius - 1.3f) * (radius - 1.3f);
    for(int dy = -radius; dy <= radius; dy++) {
        int y = cy + dy;
        if(y < 0 || y >= H) continue;
        for(int dx = -radius; dx <= radius; dx++) {
            float far = (float)(dx * dx + dy * dy);
            int x = cx + dx;
            if(far > rim || x < 0 || x >= W) continue;
            float below = dx * sn + dy * cs - drop;
            float along = dx * cs - dy * sn;
            int step = js_round(fabsf(below) / rung);
            uint32_t col;
            if(fabsf(fabsf(below) - step * rung) < 0.5f &&
               fabsf(along) < (step == 0 ? radius : (step & 1) ? radius * 0.2f : radius * 0.36f))
                col = WHITE_C;
            else if(below < 0)
                col = below > -rung ? BALL_SKY_LOW_C : BALL_SKY_C;
            else
                col = below < rung ? BALL_GROUND_HIGH_C : BALL_GROUND_C;
            fb->color[y * W + x] = far > shade ? mix_color(col, BLACK_C, 96) : col;
        }
    }
    Layer to = {fb->width, fb->height, fb->color};
    int wing = js_round(radius * 0.3f);
    if(wing < 2) wing = 2;
    p_box(&to, cx - wing * 2, cy, wing, 1, AMBER_C);
    p_box(&to, cx + wing + 1, cy, wing, 1, AMBER_C);
    p_dot(&to, cx, cy, AMBER_C);
}

static void draw_tape(Fb* fb, int x, int y, int w, int h, float heading, int size) {
    Layer to = {fb->width, fb->height, fb->color};
    int mid = x + (w >> 1);
    float now = degrees_of(heading);
    float spacing = 0.62f * size;
    for(int mark = 0; mark < 24; mark++) {
        float off = mark * 15 - now;
        off -= 360 * roundf(off / 360.0f);
        int at = js_round(mid + off * spacing);
        if(mark % 6 == 0) {
            int left = at - ((3 * size) >> 1);
            if(left > x && left + 3 * size < x + w)
                p_text(&to, left, y + 2, CARDINALS[mark / 6], SCREEN_C[6], size);
        } else if(at > x && at < x + w - 1) {
            int tall = (mark % 3 == 0 ? 3 : 2) * size;
            p_box(&to, at, y + h - 1 - tall, 1, tall, SCREEN_C[4]);
        }
    }
    p_dot(&to, mid, y, AMBER_C);
    p_dot(&to, mid, y + h - 1, AMBER_C);
}

static void draw_needle(Fb* fb, int x, int y, int radius, float value) {
    Layer to = {fb->width, fb->height, fb->color};
    float angle = clampf(value, -1, 1) * 2.1f;
    p_line(&to, (float)x, (float)y, x + sinf(angle) * (radius - 2), y - cosf(angle) * (radius - 2),
           AMBER_C);
    p_dot(&to, x, y, WHITE_C);
}

static void draw_readout(Fb* fb, int x, int y, int w, int h, const Gauges* g) {
    Layer to = {fb->width, fb->height, fb->color};
    int size = (int)floorf((w - 4) / 34.0f);
    if(size < 1) size = 1;
    int row = 7 * size;
    int left = x + 2 + size;
    int top = y + ((h - 3 * row + 2 * size) >> 1);
    p_text(&to, left, top, "SPD", SCREEN_C[3], size);
    p_number(&to, left + 16 * size, top, g->speed, 3, SCREEN_C[6], size);
    p_text(&to, left, top + row, "ALT", SCREEN_C[3], size);
    p_number(&to, left + 16 * size, top + row, g->altitude, 3, SCREEN_C[6], size);
    p_text(&to, left, top + row * 2, "HDG", SCREEN_C[3], size);
    p_number(&to, left + 16 * size, top + row * 2, degrees_of(g->heading), 3, SCREEN_C[6], size);
    int barX = left + 29 * size;
    int barW = x + w - 2 - barX;
    int lit = (int)lroundf(2 + g->boost * 4);
    for(int n = 0; n < 6; n++) {
        uint32_t tone = n >= lit ? SCREEN_C[1] : n >= 4 ? AMBER_C : SCREEN_C[5];
        p_box(&to, barX, top + 3 * row - 2 * size - (n + 1) * (row >> 1) + 1, barW,
              (row >> 1) - 1, tone);
    }
}

void cockpit_init(Cockpit* c) {
    memset(c, 0, sizeof(*c));
    cockpit_colors_init();
}

void cockpit_resize(Cockpit* c, int width, int height) {
    free(c->bow);
    free(c->dash);
    c->bow = NULL;
    c->dash = NULL;
    plan_cockpit(&c->p, width, height);
    paint_bow(c);
    paint_dash(c);
    c->ready = true;
}

void cockpit_draw(Cockpit* c, Fb* fb, const Cam* cam, const World* world, float craftX,
                  float craftY, float craftYaw, const Gauges* g, float arrival) {
    if(!c->ready) return;
    const CockpitPlan* p = &c->p;
    float a = clampf(arrival, 0, 1);
    float away = (1 - a) * (1 - a) * (1 - a);
    float sway = -g->turn * 3;
    int shake = (g->boost > 0.5f && (((int)(g->time * 30)) & 1) == 1) ? 1 : 0;
    stamp(fb, c->bow, c->bowW, c->bowH, js_round(sway * 0.4f) - MARGIN,
          -js_round(away * c->bowH));
    if(away < 0.002f) draw_hud(fb, cam, g, p);

    int left = js_round(sway) - MARGIN;
    int top = p->top + shake + js_round(away * c->dashH);
    stamp(fb, c->dash, c->dashW, c->dashH, left, top);
    draw_map(fb, left + p->map.x, top + p->map.y, p->map.w, p->map.h, world, craftX, craftY,
             craftYaw);
    draw_readout(fb, left + p->data.x, top + p->data.y, p->data.w, p->data.h, g);
    draw_tape(fb, left + p->tape.x, top + p->tape.y, p->tape.w, p->tape.h, g->heading, p->letters);
    draw_ball(fb, left + p->ball.x, top + p->ball.y, p->ball.r, g->roll, g->pitch);
    draw_needle(fb, left + p->dials[0].x, top + p->dials[0].y, p->dials[0].r, g->turn);
    draw_needle(fb, left + p->dials[1].x, top + p->dials[1].y, p->dials[1].r, g->climb);
    for(int n = 0; n < 4; n++) {
        bool on = n == 0 ? g->boost > 0.3f
                  : n == 1 ? (g->low && (((int)(g->time * 6)) & 1) == 0)
                  : n == 2 ? g->rolling
                           : g->idle;
        p_box(&(Layer){fb->width, fb->height, fb->color}, left + lamp_x(p, n), top + p->lamp.y,
              p->lamp.w, p->lamp.h, LAMPS_C[n][on ? 0 : 1]);
    }
}
