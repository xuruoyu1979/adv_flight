#include "game.h"
#include <stdio.h>

#define TRAIL_POINTS 120
#define TRAIL_GAP 3.0f
#define FADE_NEAR 30.0f
#define FADE_FAR 70.0f
#define FADE_SHARE 0.54f


// Shared by the roll sheet and the terrain mipmap cache (only one is active
// at a time: the sheet is used in banked cockpit frames, the mipmap otherwise).
static uint8_t g_pool[SHEET_POOL_BYTES] __attribute__((aligned(16)));

static const Tune DEFAULT_TUNE = {
    .speed = 84, .boost = 1.7f, .turnRate = 1.4f, .bank = 0.8f, .altitude = 58, .ceiling = 230,
    .clearance = 9, .viewSeconds = 1.2f, .cameraFollow = 0.5f, .chaseDistance = 130, .chaseAngle = 15,
    .chaseWidth = 0.21f, .cockpitLook = 50, .cockpitEye = 2.5f, .cockpitLens = 0.62f,
    .cockpitPitch = 0.6f, .cockpitRoll = 1.0f, .holdSeconds = 0.22f, .rollSeconds = 0.75f,
    .trailSeconds = 2.0f, .craftWidth = 31,
};

typedef struct {
    float at, speed;
} Glide;

struct Game {
    World world;
    Model model;
    Tune tune;
    Fb fb;
    Sheet sheet;
    Cockpit cockpit;
    Cam cam;
    Axes axes;
    float fadeNear, fadeFar;

    struct {
        float x, y, z, yaw, yawRate, roll, pitch, spin;
        int spinDir;
    } craft;
    struct {
        float x, y, idle, heldFor, turn, climb;
        bool pointing, held, boost, byKeys;
    } input;
    Vec3 focus, look;
    Pose pose;
    Caster caster;
    Gauges gauges;
    float trails[2][TRAIL_POINTS * 4];
    int trailHead, trailCount;
    float trailX, trailY;
    Vec3 tip;

    float time, boost, speed, altGoal, floor, climbRate;
    bool handsOn;
    int goal;
    Glide inChase, inCockpit;
    float overheadHeading, chaseHeading, headingGap, heading;
    float eyeLift, tilt, viewRoll, spread, spreadGoal;
};

static inline float ease(float dt, float rate) {
    return 1 - expf(-dt * rate);
}

static inline float inout(float t) {
    return t < 0.5f ? 2 * t * t : 1 - 2 * (1 - t) * (1 - t);
}

static void glide_step(Glide* p, float goal, float pull, float dt) {
    p->speed += (pull * pull * (goal - p->at) - 2 * pull * p->speed) * dt;
    p->at = clampf(p->at + p->speed * dt, 0, 1);
    if(fabsf(p->at - goal) < 0.0005f && fabsf(p->speed) < 0.005f) {
        p->at = goal;
        p->speed = 0;
    }
}

static float spin_angle(const Game* g) {
    if(g->craft.spin < 0) return 0;
    return g->craft.spinDir * PI_F * 2 * inout(g->craft.spin);
}

static float ground_ahead(const Game* g) {
    float fx = sinf(g->craft.yaw);
    float fy = -cosf(g->craft.yaw);
    float top = 0;
    for(float along = 0; along <= g->speed * 0.7f; along += 12) {
        for(float across = -8; across <= 8; across += 8) {
            float h = world_ground_at(&g->world, g->craft.x + fx * along - fy * across,
                                      g->craft.y + fy * along + fx * across);
            if(h > top) top = h;
        }
    }
    return top;
}

static void wingtip(Game* g, int side) {
    float a = g->model.wingA[side], b = g->model.wingB[side], z = g->model.wingZ[side];
    float s = g->pose.scale;
    Vec3* tip = &g->tip;
    tip->x = g->craft.x + (a * g->axes.rx + b * g->axes.fx + z * g->axes.ux) * s;
    tip->y = g->craft.y + (a * g->axes.ry + b * g->axes.fy + z * g->axes.uy) * s;
    tip->alt = g->craft.z + (a * g->axes.rz + b * g->axes.fz + z * g->axes.uz) * s;
}

static void frame_camera(Game* g, float dt, float vx, float vy) {
    const Tune* tune = &g->tune;
    float chase = g->inChase.at;
    float seat = g->inCockpit.at;
    float top = fmaxf(0, 1 - chase - seat);
    float behind = 1 - top;

    float lead = (20 + 14 * g->boost) * top;
    float goalX = g->craft.x + sinf(g->craft.yaw) * lead;
    float goalY = g->craft.y - cosf(g->craft.yaw) * lead;
    float catchUp = ease(dt, 3.5f);
    g->focus.x += vx * dt + (goalX - (g->focus.x + vx * dt)) * catchUp;
    g->focus.y += vy * dt + (goalY - (g->focus.y + vy * dt)) * catchUp;
    g->focus.alt += (g->craft.z - g->focus.alt) * ease(dt, 3);
    g->overheadHeading += (g->craft.yaw * tune->cameraFollow - g->overheadHeading) * ease(dt, 1.6f);
    g->chaseHeading += (g->craft.yaw - g->chaseHeading) * ease(dt, 3.2f);
    float gap = g->chaseHeading - g->overheadHeading;
    if(behind == 0)
        g->headingGap = wrapf(gap);
    else
        g->headingGap += wrapf(gap - g->headingGap);

    float reach = tune->cockpitLook;
    float nose = tanf(g->craft.pitch * tune->cockpitPitch);
    g->look.x = g->focus.x + (g->craft.x + sinf(g->craft.yaw) * reach - g->focus.x) * seat;
    g->look.y = g->focus.y + (g->craft.y - cosf(g->craft.yaw) * reach - g->focus.y) * seat;
    g->look.alt =
        g->focus.alt + (g->craft.z + tune->cockpitEye + nose * reach - g->focus.alt) * seat;
    g->heading = g->overheadHeading + g->headingGap * behind + (g->craft.yaw - g->chaseHeading) * seat;

    float lean = tanf(((45 * top + tune->chaseAngle * chase) * PI_F) / 180.0f) - nose * seat;
    float persp = chase / tune->chaseDistance + seat / reach;
    float lift = 0;
    if(behind > 0.3f) {
        float back = 1 / persp;
        float ground =
            world_ground_at(&g->world, g->look.x - sinf(g->heading) * back,
                            g->look.y + cosf(g->heading) * back) +
            6;
        float plain = g->look.alt + lean * back;
        float eye = fmaxf(plain, ground);
        if(eye > CLOUD_BASE - 3 && eye < TOP_Z + 3)
            eye = g->craft.z < CLOUD_BASE - 6 ? fmaxf(ground, CLOUD_BASE - 3) : TOP_Z + 3;
        lift = eye - plain;
    }
    g->eyeLift += (lift - g->eyeLift) * ease(dt, 6);
    g->tilt = lean + g->eyeLift * (1 - seat) * persp;
    g->viewRoll = (g->craft.roll * tune->cockpitRoll + spin_angle(g)) * seat * seat * (3 - 2 * seat);
}

static void settle(Game* g) {
    g->pose.x = g->craft.x;
    g->pose.y = g->craft.y;
    g->pose.z = g->craft.z;
    g->pose.yaw = g->craft.yaw;
    g->pose.roll = g->craft.roll + spin_angle(g);
    g->pose.pitch = g->craft.pitch;
    g->pose.spread = g->spread;
    g->pose.thrust = 0.35f + 0.65f * g->boost;
    stack_axes(g->pose.yaw, g->pose.roll, g->pose.pitch, &g->axes);
    cam_aim(&g->cam, g->inChase.at, g->inCockpit.at, &g->look, g->heading, g->tilt, g->fb.width,
            g->fb.height, &g->tune);
    float away = cam_project(&g->cam, g->craft.x, g->craft.y, g->craft.z) ? cam_eye_distance(&g->cam) : 0;
    g->pose.solid = clampf((away - g->fadeNear) / (g->fadeFar - g->fadeNear), 0, 1);
}

Game* game_create(int width, int height) {
    Game* g = calloc(1, sizeof(Game));
    // Allocate the two large framebuffers first, while the big contiguous
    // heap blocks are still available; smaller buffers come afterwards.
    fb_alloc(&g->fb, width, height);
    terrain_init(g_pool);
    sheet_alloc(&g->sheet, width, height, g_pool);
    world_init(&g->world);
    model_init(&g->model);
    g->tune = DEFAULT_TUNE;
    g->tune.craftWidth = (float)g->model.width;
    g->fadeFar = fminf(FADE_FAR, g->tune.chaseDistance * FADE_SHARE);
    g->fadeNear = g->fadeFar * (FADE_NEAR / FADE_FAR);
    cockpit_init(&g->cockpit);
    cam_init(&g->cam);

    g->craft.x = (float)g->world.spawnX;
    g->craft.y = (float)g->world.spawnY;
    g->craft.z = g->tune.altitude;
    g->craft.yaw = 0.9f;
    g->craft.spin = -1;
    g->craft.spinDir = 1;
    g->input.idle = 99;

    g->focus.x = g->craft.x;
    g->focus.y = g->craft.y;
    g->look.x = g->craft.x;
    g->look.y = g->craft.y;
    g->focus.alt = g->look.alt = g->craft.z;
    g->pose.scale = 1;

    g->boost = 0;
    g->speed = g->tune.speed;
    g->altGoal = g->tune.altitude;
    g->goal = 0;
    g->overheadHeading = g->craft.yaw * g->tune.cameraFollow;
    g->chaseHeading = g->craft.yaw;
    g->headingGap = wrapf(g->chaseHeading - g->overheadHeading);
    g->heading = g->overheadHeading;
    g->tilt = 1;
    g->spread = 1;
    g->spreadGoal = 1;
    g->trailX = g->craft.x;
    g->trailY = g->craft.y;

    game_resize(g, width, height);
    return g;
}

void game_resize(Game* g, int width, int height) {
    fb_set_size(&g->fb, width, height);
    cockpit_resize(&g->cockpit, width, height);
    frame_camera(g, 0, 0, 0);
    settle(g);
}

void game_set_keys(Game* g, float turn, float climb, bool boostHeld) {
    g->input.turn = clampf(turn, -1, 1);
    g->input.climb = clampf(climb, -1, 1);
    g->input.boost = boostHeld;
    if(turn != 0 || climb != 0) g->input.byKeys = true;
}

void game_next_view(Game* g) {
    g->goal = (g->goal + 1) % 3;
}

void game_roll(Game* g) {
    if(g->craft.spin >= 0) return;
    g->craft.spin = 0;
    g->craft.spinDir = g->craft.yawRate >= 0 ? 1 : -1;
}

void game_toggle_spread(Game* g) {
    g->spreadGoal = g->spreadGoal == 1 ? 4 : 1;
}

void game_update(Game* g, float seconds) {
    const Tune* tune = &g->tune;
    float dt = clampf(seconds, 0, 0.05f);
    if(dt <= 0) return;
    g->time += dt;
    g->input.idle += dt;
    if(g->input.held) g->input.heldFor += dt;

    bool pushing = (g->input.held && g->input.heldFor >= tune->holdSeconds) || g->input.boost;
    g->boost += ((pushing ? 1.0f : 0.0f) - g->boost) * ease(dt, pushing ? 5 : 2.5f);
    g->speed = tune->speed * (1 + (tune->boost - 1) * g->boost);
    float climbMax = g->speed * 0.5f;

    float want = 0;
    g->handsOn = true;
    if(g->input.turn != 0) {
        want = g->input.turn * tune->turnRate;
    } else if(!g->input.byKeys) {
        want = tune->turnRate * (0.55f * sinf(g->time * 0.37f) + 0.35f * sinf(g->time * 0.83f + 2));
        g->handsOn = false;
    }
    if(g->input.climb != 0) {
        g->altGoal += g->input.climb * climbMax * dt;
    } else if(!g->handsOn) {
        g->altGoal += (tune->altitude - g->altGoal) * ease(dt, 0.8f);
    }

    g->craft.yawRate += (want - g->craft.yawRate) * ease(dt, 2.8f);
    g->craft.yaw += g->craft.yawRate * dt;
    float bank = clampf(g->craft.yawRate / tune->turnRate, -1, 1) * tune->bank;
    g->craft.roll += (bank - g->craft.roll) * ease(dt, 5);
    float vx = sinf(g->craft.yaw) * g->speed;
    float vy = -cosf(g->craft.yaw) * g->speed;
    g->craft.x += vx * dt;
    g->craft.y += vy * dt;
    if(g->craft.spin >= 0) {
        g->craft.spin += dt / tune->rollSeconds;
        if(g->craft.spin >= 1) g->craft.spin = -1;
    }
    float floorNow = ground_ahead(g) + tune->clearance;
    g->floor += (floorNow - g->floor) * ease(dt, floorNow > g->floor ? 9 : 3);
    g->altGoal = clampf(g->altGoal, g->floor, fmaxf(g->floor, tune->ceiling));
    float before = g->craft.z;
    g->craft.z += clampf((g->altGoal - g->craft.z) * ease(dt, 3), -climbMax * dt, climbMax * dt);
    float hard = world_ground_at(&g->world, g->craft.x, g->craft.y) + tune->clearance * 0.6f;
    if(g->craft.z < hard) g->craft.z += (hard - g->craft.z) * ease(dt, 20);
    g->climbRate += ((g->craft.z - before) / dt - g->climbRate) * ease(dt, 6);
    g->craft.pitch +=
        (clampf(g->climbRate / fmaxf(20, g->speed), -0.5f, 0.5f) - g->craft.pitch) * ease(dt, 4);

    g->spread += (g->spreadGoal - g->spread) * ease(dt, 7);

    float pull = 4.6f / tune->viewSeconds;
    glide_step(&g->inChase, g->goal == 1 ? 1 : 0, pull, dt);
    glide_step(&g->inCockpit, g->goal == 2 ? 1 : 0, pull, dt);
    frame_camera(g, dt, vx, vy);
    settle(g);

    float moved = (g->craft.x - g->trailX) * (g->craft.x - g->trailX) +
                  (g->craft.y - g->trailY) * (g->craft.y - g->trailY);
    if(moved > TRAIL_GAP * TRAIL_GAP) {
        g->trailX = g->craft.x;
        g->trailY = g->craft.y;
        for(int side = 0; side < 2; side++) {
            wingtip(g, side);
            int o = g->trailHead * 4;
            g->trails[side][o] = g->tip.x;
            g->trails[side][o + 1] = g->tip.y;
            g->trails[side][o + 2] = g->tip.alt;
            g->trails[side][o + 3] = g->time;
        }
        g->trailHead = (g->trailHead + 1) % TRAIL_POINTS;
        if(g->trailCount < TRAIL_POINTS) g->trailCount++;
    }
}

static void draw_trails(Game* g, Fb* to) {
    if(g->spread > 1.5f) return;
    int W = to->width, H = to->height;
    const uint32_t* tones = g->world.palette.trail;
    for(int side = 0; side < 2; side++) {
        const float* points = g->trails[side];
        wingtip(g, side);
        bool joined = cam_project(&g->cam, g->tip.x, g->tip.y, g->tip.alt) &&
                      cam_eye_distance(&g->cam) >= g->fadeNear;
        float fromX = g->cam.sx, fromY = g->cam.sy;
        for(int n = 0; n < g->trailCount; n++) {
            int o = ((g->trailHead - 1 - n + TRAIL_POINTS) % TRAIL_POINTS) * 4;
            float age = (g->time - points[o + 3]) / g->tune.trailSeconds;
            if(age >= 1) break;
            if(!cam_project(&g->cam, points[o], points[o + 1], points[o + 2]) ||
               cam_eye_distance(&g->cam) < g->fadeNear) {
                joined = false;
                continue;
            }
            float toX = g->cam.sx, toY = g->cam.sy;
            int steps = (int)ceilf(fmaxf(fabsf(toX - fromX), fabsf(toY - fromY)));
            if(joined && steps < 400) {
                uint32_t tone = tones[age < 0.3f ? 0 : age < 0.65f ? 1 : 2];
                float strength = (1 - age) * 16;
                int thick = g->cam.scale > 2.2f ? 2 : 1;
                int16_t nearQ = depth_pack(g->cam.depth - 1);
                int denom = steps ? steps : 1;
                for(int i = 0; i <= steps; i++) {
                    int x0 = js_round(fromX + ((toX - fromX) * i) / denom);
                    int y0 = js_round(fromY + ((toY - fromY) * i) / denom);
                    for(int y = y0; y < y0 + thick; y++) {
                        for(int x = x0; x < x0 + thick; x++) {
                            if(x < 0 || y < 0 || x >= W || y >= H) continue;
                            int at = y * W + x;
                            if(to->depth[at] < nearQ) continue;
                            if(strength > BAYER4[((y & 3) << 2) | (x & 3)]) to->color[at] = tone;
                        }
                    }
                }
            }
            fromX = toX;
            fromY = toY;
            joined = true;
        }
    }
}

Fb* game_render(Game* g) {
    const Tune* tune = &g->tune;
    bool banked = fabsf(g->viewRoll) > 0.0015f;
    terrain_set_banked(banked);
    Fb* fb = &g->fb;
    Fb* to = banked ? &g->sheet.fb : fb;
    float cx = g->cam.cx, cy = g->cam.cy;
    if(banked) {
        sheet_fit(&g->sheet, fb->width, fb->height, cx, cy, g->viewRoll);
        g->cam.cx = (float)g->sheet.cx;
        g->cam.cy = (float)g->sheet.cy;
        memset(g->sheet.fb.mask, 0,
               ((size_t)g->sheet.fb.width * g->sheet.fb.height + 7) / 8);
    }
    fb_clear(to);
    g->caster.x = g->craft.x;
    g->caster.y = g->craft.y;
    g->caster.z = g->craft.z;
    g->caster.cos_ = cosf(g->craft.yaw);
    g->caster.sin_ = sinf(g->craft.yaw);
    float cr = fabsf(cosf(g->pose.roll));
    if(cr < 0.3f) cr = 0.3f;
    g->caster.across = 1 / (cr * g->pose.scale);
    g->caster.along = 1 / g->pose.scale;
    g->caster.footprint = g->model.footprint;
    g->caster.width = g->model.width;
    g->caster.length = g->model.length;
    g->caster.pivotK = g->model.pivotK;
    draw_world(to, &g->cam, &g->world, g->time, g->spread < 1.5f ? &g->caster : NULL);
    draw_sky(to, &g->cam, &g->world, fb->height * 0.7f);
    draw_trails(g, to);
    draw_stack(to, &g->cam, &g->model, &g->pose, g->time);
    if(banked) {
        g->cam.cx = cx;
        g->cam.cy = cy;
        paste_rolled(fb, &g->sheet, cx, cy, g->viewRoll);
    }

    if(g->inCockpit.at > 0.4f) {
        g->gauges.speed = g->speed;
        g->gauges.altitude = g->craft.z;
        g->gauges.heading = g->craft.yaw;
        g->gauges.turn = clampf(g->craft.yawRate / tune->turnRate, -1, 1);
        g->gauges.climb = clampf(g->climbRate / (tune->speed * 0.5f), -1, 1);
        g->gauges.boost = g->boost;
        g->gauges.roll = g->viewRoll;
        g->gauges.pitch = g->craft.pitch;
        g->gauges.horizon = -(g->cam.zoom * g->cam.tilt) / g->cam.persp;
        g->gauges.low = g->craft.z - g->floor < 2;
        g->gauges.rolling = g->craft.spin >= 0;
        g->gauges.idle = !g->handsOn;
        g->gauges.time = g->time;
        cockpit_draw(&g->cockpit, fb, &g->cam, &g->world, g->craft.x, g->craft.y, g->craft.yaw,
                     &g->gauges, (g->inCockpit.at - 0.4f) / 0.6f);
    }
    return fb;
}

void game_debug(Game* g) {
    printf("craft=%.2f,%.2f,%.2f yaw=%.3f cam=%.2f,%.2f alt=%.2f persp=%.4f tilt=%.3f zoom=%.3f cx=%.1f cy=%.1f heading=%.3f inChase=%.3f inCockpit=%.3f pose=%.2f,%.2f,%.2f scale=%.3f solid=%.3f spread=%.2f\n",
        g->craft.x, g->craft.y, g->craft.z, g->craft.yaw,
        g->cam.x, g->cam.y, g->cam.alt, g->cam.persp, g->cam.tilt, g->cam.zoom, g->cam.cx, g->cam.cy,
        g->heading, g->inChase.at, g->inCockpit.at,
        g->pose.x, g->pose.y, g->pose.z, g->pose.scale, g->pose.solid, g->spread);
}
