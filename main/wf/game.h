// Ported from worldfight/src/game.js: flight, levels, morphing, camera and render order.
#pragma once
#include "kit.h"
#include "world.h"
#include "camera.h"
#include "model.h"
#include "stack.h"
#include "terrain.h"
#include "roll.h"
#include "cockpit.h"
#include "state.h"
#include "effects.h"
#include "dogfight.h"
#include "hud.h"

static constexpr int TRAIL_POINTS = 120;
static constexpr float TRAIL_GAP = 3.0f;
static constexpr float FADE_NEAR = 30.0f;
static constexpr float FADE_FAR = 70.0f;
static constexpr float FADE_SHARE = 0.54f;
static constexpr float WF_EDGE = 24.0f;
static constexpr float WF_FENCE = 90.0f;
static constexpr float WF_ARRIVE = 150.0f;
static constexpr float WF_SKIM = 30.0f;
static constexpr float WF_MOTES = 56.0f;

static inline float easeRate(float dt, float rate) { return 1.0f - expf(-dt * rate); }
static inline float inOutF(float t) { return t < 0.5f ? 2.0f * t * t : 1.0f - 2.0f * (1.0f - t) * (1.0f - t); }

struct Glide { float at = 0, speed = 0; };
static void glideStep(Glide& part, float goal, float pull, float dt) {
    part.speed += (pull * pull * (goal - part.at) - 2.0f * pull * part.speed) * dt;
    part.at = clampf(part.at + part.speed * dt, 0.0f, 1.0f);
    if (fabsf(part.at - goal) < 0.0005f && fabsf(part.speed) < 0.005f) { part.at = goal; part.speed = 0; }
}

struct Door { float x = 0, y = 0, reach = 0; const char* label = ""; };

struct InputState {
    float x = 0, y = 0;
    bool pointing = false;
    float idle = 99;
    bool held = false;
    float heldFor = 0;
    float turn = 0, climb = 0;
    bool boost = false;
    bool byKeys = false;
    bool trigger = false;
};

struct Tip3 { float x, y, z; };

struct Game {
    World worlds[3];
    World* world = nullptr;
    int level = 0;
    Model rocket, plane, rival, rivalHit, planeHit;
    int modelKind = 0; // 0 rocket, 1 plane
    Tune tune;
    float fadeFar = 70, fadeNear = 30;
    Heard heard;
    Feel feel;
    Effects fx;
    Fight fight;
    Framebuffer fb;
    Sheet sheet;
    Cockpit cockpit;
    Camera cam;
    StackAxes axes;
    Door doors[2];
    Craft craft;
    InputState input;
    Look focus, look;
    Pose pose;
    Caster caster;
    HudState hud;
    Gauges gauges;
    bool worldsReady = false;

    float trails[2][TRAIL_POINTS * 4] = {};
    int trailHead = 0, trailCount = 0;
    float trailX = 0, trailY = 0;

    float time = 0, boost = 0, speed = 84, altGoal = 58, floorZ = 0, climbRate = 0;
    bool handsOn = false;
    int goal = 0;
    Glide inChase, inCockpit;
    float overheadHeading = 0, chaseHeading = 0, headingGap = 0, heading = 0;
    float eyeLift = 0, tilt = 1, viewRoll = 0;
    float shiftWay = 0, shiftAt = 0;
    bool swapped = false;
    float cover = 0;
    float form = 0;
    float slow = 0, rollRest = 0, wreck = -1;
    bool gone = false;
    float wakeDue = 0, smokeDue = 0;

    bool inCity() const { return LEVELS[level].city; }
    bool armed() const { return inCity() && shiftWay == 0 && form >= 1.0f && fight.outcome == Outcome::Playing && wreck < 0; }
    bool canRestart() const { return inCity() && shiftWay == 0 && fight.outcome != Outcome::Playing && fight.overFor > (fight.outcome == Outcome::Lost ? 2.4f : 1.6f); }
    float spinAngle() const { return (craft.spin < 0 ? 0.0f : craft.spinDir * PI_F * 2.0f * inOutF(craft.spin)) + (wreck >= 0 ? wreck * 5.0f : 0.0f); }
    Model& currentModel() { return modelKind == 0 ? rocket : plane; }

    void initWorlds() {
        if (!worldsReady) { ::initWorlds(worlds); worldsReady = true; }
    }

    void init(int startLevel = 0, int startView = 0, int width = 200, int height = 120) {
        // Allocate the large framebuffer first, while the heap is still one big block.
        fb.resize(width, height);
        initWorlds();
        rocket = buildCraft();
        plane = buildPlane();
        rival = buildRival();
        rivalHit = flashOf(rival);
        planeHit = flashOf(plane, 255, 214, 206);
        level = imax(0, imin(LEVEL_COUNT - 1, startLevel));
        world = &worlds[level];
        modelKind = LEVELS[level].city ? 1 : 0;
        tune = Tune();
        tune.craftWidth = (float)rocket.width;
        fadeFar = fminf(FADE_FAR, tune.chaseDistance * FADE_SHARE);
        fadeNear = fadeFar * (FADE_NEAR / FADE_FAR);
        for (int n = 0; n + 1 < LEVEL_COUNT; ++n) {
            const MapSpec& here = WF_MAPS[n];
            const MapSpec& below = WF_MAPS[n + 1];
            doors[n].x = (float)acrossX(below, here, WORLD_SIZE / 2.0);
            doors[n].y = (float)acrossY(below, here, WORLD_SIZE / 2.0);
            doors[n].reach = fmaxf(100.0f, (float)((below.span / here.span) * WORLD_SIZE / 2.0) + 50.0f);
            doors[n].label = LEVELS[n + 1].label;
        }
        heard = Heard();
        feel = Feel();
        fx.init(&heard, &feel);
        fight = Fight();
        fight.bind(&tune, &fx, &heard, &feel);
        craft = Craft();
        craft.x = WF_SPAWN[level][0]; craft.y = WF_SPAWN[level][1];
        craft.z = tune.altitude; craft.yaw = 0.9f; craft.spin = -1;
        input = InputState();
        focus = {craft.x, craft.y, craft.z};
        look = focus;
        pose = Pose();
        caster = Caster();
        hud = HudState();
        gauges = Gauges();
        memset(trails, 0, sizeof(trails));
        time = 0; boost = 0; speed = tune.speed; altGoal = tune.altitude; floorZ = 0; climbRate = 0;
        handsOn = false;
        goal = imax(0, imin(2, startView));
        inChase = {goal == 1 ? 1.0f : 0.0f, 0.0f};
        inCockpit = {goal == 2 ? 1.0f : 0.0f, 0.0f};
        overheadHeading = craft.yaw * tune.cameraFollow;
        chaseHeading = craft.yaw;
        headingGap = wrapAngle(chaseHeading - overheadHeading);
        heading = overheadHeading;
        eyeLift = 0; tilt = 1; viewRoll = 0;
        shiftWay = 0; shiftAt = 0; swapped = false; cover = 0;
        form = LEVELS[level].city ? 1.0f : 0.0f;
        slow = 0; rollRest = 0; wreck = -1; gone = false; wakeDue = 0; smokeDue = 0;
        trailHead = 0; trailCount = 0; trailX = craft.x; trailY = craft.y;
        cockpit.resize(width, height);
        if (inCity()) fight.begin(craft, *world);
        frameCamera(0, 0, 0);
        settle();
    }

    float doorGap(int axis) const {
        const Door& door = doors[level];
        float gap = axis == 0 ? door.x - craft.x : door.y - craft.y;
        if (level == 0 && axis == 0) gap -= WORLD_SIZE * roundf(gap / WORLD_SIZE);
        return gap;
    }
    bool overDoor() const {
        if (level >= 2) return false;
        return fmaxf(fabsf(doorGap(0)), fabsf(doorGap(1))) < doors[level].reach;
    }
    float groundAhead() const {
        float fx = sinf(craft.yaw), fy = -cosf(craft.yaw);
        float top = 0;
        for (float along = 0; along <= speed * 0.7f; along += 12.0f) {
            for (float across = -8; across <= 8; across += 8.0f) {
                int h = ::groundAt(*world, craft.x + fx * along - fy * across, craft.y + fy * along + fx * across);
                if ((float)h > top) top = (float)h;
            }
        }
        return top;
    }
    Tip3 wingtip(int side) const {
        const NozzlePos& at = currentModelConst().wingtips[side];
        float s = pose.scale;
        return {
            craft.x + (at.a * axes.rx + at.b * axes.fx + at.z * axes.ux) * s,
            craft.y + (at.a * axes.ry + at.b * axes.fy + at.z * axes.uy) * s,
            craft.z + (at.a * axes.rz + at.b * axes.fz + at.z * axes.uz) * s
        };
    }
    const Model& currentModelConst() const { return modelKind == 0 ? rocket : plane; }

    void swapLevel(int to) {
        int fromLevel = level;
        bool down = to > level;
        if (inCity()) fight.end();
        level = to;
        world = &worlds[to];
        float x = (float)acrossX(WF_MAPS[fromLevel], WF_MAPS[level], craft.x);
        float y = (float)acrossY(WF_MAPS[fromLevel], WF_MAPS[level], craft.y);
        if (level == 0) x = fmodf(fmodf(x, (float)WORLD_SIZE) + WORLD_SIZE, (float)WORLD_SIZE);
        else {
            float room = down ? WF_ARRIVE : WF_EDGE * 2.0f;
            x = clampf(x, room, WORLD_SIZE - room);
            y = clampf(y, room, WORLD_SIZE - room);
        }
        focus.x += x - craft.x;
        focus.y += y - craft.y;
        craft.x = x; craft.y = y;
        if (down) craft.z = fmaxf(craft.z, tune.ceiling * 0.6f);
        altGoal = tune.altitude;
        focus.alt = craft.z;
        floorZ = 0;
        trailCount = 0; trailX = x; trailY = y;
        wreck = -1; gone = false;
        fx.clear();
        if (inCity()) fight.begin(craft, *world);
    }

    void frameCamera(float dt, float vx, float vy) {
        float chase = inChase.at, seat = inCockpit.at;
        float top = fmaxf(0.0f, 1.0f - chase - seat);
        float behind = 1.0f - top;
        float lead = fminf(20.0f + 14.0f * boost, (float)imin(fb.width, fb.height) * 0.2f) * top;
        float goalX = craft.x + sinf(craft.yaw) * lead;
        float goalY = craft.y - cosf(craft.yaw) * lead;
        float catchUp = easeRate(dt, 3.5f);
        focus.x += vx * dt + (goalX - (focus.x + vx * dt)) * catchUp;
        focus.y += vy * dt + (goalY - (focus.y + vy * dt)) * catchUp;
        focus.alt += (craft.z - focus.alt) * easeRate(dt, 3.0f);
        overheadHeading += (craft.yaw * tune.cameraFollow - overheadHeading) * easeRate(dt, 1.6f);
        chaseHeading += (craft.yaw - chaseHeading) * easeRate(dt, 3.2f);
        float gap = chaseHeading - overheadHeading;
        if (behind == 0.0f) headingGap = wrapAngle(gap);
        else headingGap += wrapAngle(gap - headingGap);
        float reach = tune.cockpitLook;
        float nose = tanf(craft.pitch * tune.cockpitPitch);
        look.x = focus.x + (craft.x + sinf(craft.yaw) * reach - focus.x) * seat;
        look.y = focus.y + (craft.y - cosf(craft.yaw) * reach - focus.y) * seat;
        look.alt = focus.alt + (craft.z + tune.cockpitEye + nose * reach - focus.alt) * seat;
        heading = overheadHeading + headingGap * behind + (craft.yaw - chaseHeading) * seat;
        float lean = tanf(((45.0f * top + tune.chaseAngle * chase) * PI_F) / 180.0f) - nose * seat;
        float persp = chase / tune.chaseDistance + seat / reach;
        float lift = 0;
        if (behind > 0.3f) {
            float back = 1.0f / persp;
            float ground = (float)::groundAt(*world, look.x - sinf(heading) * back, look.y + cosf(heading) * back) + 6.0f;
            float plain = look.alt + lean * back;
            float eye = fmaxf(plain, ground);
            if (eye > CLOUD_BASE - 3 && eye < TOP_Z + 3)
                eye = craft.z < CLOUD_BASE - 6 ? fmaxf(ground, (float)CLOUD_BASE - 3) : (float)TOP_Z + 3;
            lift = eye - plain;
        }
        eyeLift += (lift - eyeLift) * easeRate(dt, 6.0f);
        tilt = lean + eyeLift * (1.0f - seat) * persp;
        viewRoll = (craft.roll * tune.cockpitRoll + spinAngle()) * seat * seat * (3.0f - 2.0f * seat);
    }

    void settle() {
        pose.x = craft.x; pose.y = craft.y; pose.z = craft.z;
        pose.yaw = craft.yaw;
        pose.roll = craft.roll + spinAngle();
        pose.pitch = craft.pitch;
        pose.thrust = wreck >= 0 ? 0.0f : 0.35f + 0.65f * boost;
        axes = stackAxes(pose.yaw, pose.roll, pose.pitch);
        aimCamera(cam, inChase.at, inCockpit.at, look, heading, tilt, fb.width, fb.height, tune);
        cam.zoom *= 1.0f - 0.08f * boost * (inChase.at + inCockpit.at);
        if (shiftWay != 0.0f) {
            float u = shiftAt < 0.5f ? shiftAt * 2.0f : (1.0f - shiftAt) * 2.0f;
            float closing = shiftAt < 0.5f && shiftWay < 0 ? 0.0f : u * u;
            cam.zoom *= 1.0f + (tune.shiftZoom - 1.0f) * closing;
            cover = clampf((u - 0.3f) / 0.6f, 0.0f, 1.0f);
        } else cover = 0;
        if (feel.shake > 0) {
            float reach = feel.shake * fmaxf(2.0f, (float)imin(fb.width, fb.height) * 0.035f);
            int beat = (int)(time * 60.0f);
            cam.cx += jsround((hash2i(beat, 3) / 127.5f - 1.0f) * reach);
            cam.cy += jsround((hash2i(beat, 11) / 127.5f - 1.0f) * reach);
        }
        float away = project(cam, craft.x, craft.y, craft.z) ? eyeDistance(cam) : 0.0f;
        pose.solid = gone ? 0.0f : clampf((away - fadeNear) / (fadeFar - fadeNear), 0.0f, 1.0f);
    }

    bool restart() {
        if (!canRestart()) return false;
        wreck = -1; gone = false;
        altGoal = tune.altitude;
        trailCount = 0;
        fight.begin(craft, *world);
        heard.restart++;
        return true;
    }

    void roll() {
        if (craft.spin >= 0 || rollRest > 0 || wreck >= 0) return;
        craft.spin = 0;
        craft.spinDir = craft.yawRate >= 0 ? 1 : -1;
        heard.roll++;
    }
    bool descend() {
        if (shiftWay != 0 || !overDoor()) return false;
        shiftWay = 1; shiftAt = 0; swapped = false;
        return true;
    }
    bool ascend() {
        if (shiftWay != 0 || level == 0) return false;
        shiftWay = -1; shiftAt = 0; swapped = false;
        return true;
    }

    void update(float seconds) {
        float real = clampf(seconds, 0.0f, 0.05f);
        if (real <= 0.0f) return;
        if (feel.slow > 0) feel.slow -= real;
        float slowGoal = feel.slow > 0.25f ? 1.0f : 0.0f;
        slow += (slowGoal - slow) * easeRate(real, slowGoal ? 30.0f : 7.0f);
        if (slow < 0.004f && slowGoal == 0) slow = 0;
        float dt = real * (1.0f - (1.0f - tune.slowRate) * slow);
        time += dt;
        input.idle += real;
        if (input.held) input.heldFor += real;
        feel.noteAge += real;
        feel.shake = feel.shake < 0.03f ? 0.0f : feel.shake * expf(-real * 6.0f);
        feel.flash = feel.flash < 0.03f ? 0.0f : feel.flash * expf(-real * 8.0f);
        if (rollRest > 0) rollRest -= real;

        if (shiftWay != 0.0f) {
            if (swapped || form == 0.0f || form == 1.0f) shiftAt += dt / tune.shiftSeconds;
            if (!swapped && shiftAt >= 0.5f) { swapLevel(level + (int)shiftWay); swapped = true; }
            if (shiftAt >= 1.0f) shiftWay = 0;
        }
        bool city = inCity();
        bool fenced = city && shiftWay == 0 && fight.outcome == Outcome::Playing;
        float edge = fminf(fminf(craft.x, craft.y), fminf(WORLD_SIZE - craft.x, WORLD_SIZE - craft.y));
        // Leaving a country/city no longer auto-ascends (it was too easy to drop out
        // of USA/SF by accident); use Backspace exactly when you want to go up.

        float formGoal = city ? 1.0f : 0.0f;
        if (form != formGoal && cover < 0.35f) {
            if (form == 0.0f || form == 1.0f) { heard.morph++; feel.note(formGoal > 0.5f ? 1 : 2, 0); }
            float before = form;
            form = clampf(form + ((formGoal > form ? 1.0f : -1.0f) * dt) / tune.morphSeconds, 0.0f, 1.0f);
            if ((before < 0.5f) != (form < 0.5f)) {
                modelKind = form >= 0.5f ? 1 : 0;
                trailCount = 0;
                for (int n = 0; n < 3; ++n) fx.sparks(craft.x, craft.y, craft.z);
                feel.flash = fmaxf(feel.flash, 0.3f);
            }
        }
        float turnRate = tune.turnRate * (1.0f + (tune.planeTurn - 1.0f) * form);
        bool holding = input.held && input.heldFor >= tune.holdSeconds;
        bool pushing = wreck < 0 && (input.boost || (holding && !city));
        boost += ((pushing ? 1.0f : 0.0f) - boost) * easeRate(dt, pushing ? 5.0f : 2.5f);
        speed = tune.speed * tune.levelSpeed[level] * (1.0f + (tune.boost - 1.0f) * boost) * (shiftWay != 0 ? 0.2f : 1.0f);
        if (wreck >= 0) speed = gone ? 0.0f : speed * 0.8f;
        float climbMax = tune.speed * 0.5f;

        bool behind = inChase.at + inCockpit.at > 0.5f;
        bool pointing = input.pointing && input.idle < 6.0f && !input.byKeys;
        float craftX = cam.cx, craftY = cam.cy;
        if (inCockpit.at < 0.5f && project(cam, craft.x, craft.y, craft.z)) { craftX = cam.sx; craftY = cam.sy; }
        float want = 0.0f;
        handsOn = true;
        if (wreck >= 0) {
            want = turnRate * 0.6f * craft.spinDir;
            altGoal = floorZ;
        } else if (input.turn != 0.0f) {
            want = input.turn * turnRate;
        } else if (pointing && behind) {
            float t = clampf((input.x - cam.cx) / (fb.width * 0.28f), -1.0f, 1.0f);
            if (fabsf(t) > 0.06f) want = t * turnRate;
        } else if (pointing) {
            float px = input.x - craftX, py = input.y - craftY;
            if (px * px + py * py > 14.0f * 14.0f) {
                float wx = px * cam.cosv - py * cam.sinv;
                float wy = px * cam.sinv + py * cam.cosv;
                want = clampf(wrapAngle(atan2f(wx, -wy) - craft.yaw) * 2.5f, -turnRate, turnRate);
            }
        } else if (!input.byKeys) {
            want = 0.0f;
            handsOn = false;
        }
        if (fenced && wreck < 0 && edge < WF_EDGE + WF_FENCE) {
            want = clampf(wrapAngle(atan2f(WORLD_SIZE / 2.0f - craft.x, -(WORLD_SIZE / 2.0f - craft.y)) - craft.yaw) * 3.0f, -turnRate, turnRate);
            if (feel.noteAge > 1.0f) feel.note(7, 0);
        }
        if (wreck >= 0) {
        } else if (input.climb != 0.0f) {
            altGoal += input.climb * climbMax * dt;
        } else if (pointing && behind) {
            float raw = clampf((craftY - input.y) / (fb.height * 0.4f), -1.0f, 1.0f);
            float sgn = raw > 0 ? 1.0f : raw < 0 ? -1.0f : 0.0f;
            float up = (sgn * fmaxf(0.0f, fabsf(raw) - 0.08f)) / 0.92f;
            altGoal = up >= 0 ? tune.altitude + up * (tune.ceiling - tune.altitude)
                              : tune.altitude + up * (tune.altitude - floorZ);
        } else if (!handsOn) {
            altGoal += (tune.altitude - altGoal) * easeRate(dt, 0.8f);
        }

        craft.yawRate += (want - craft.yawRate) * easeRate(dt, 2.8f);
        craft.yaw += craft.yawRate * dt;
        float bank = clampf(craft.yawRate / turnRate, -1.0f, 1.0f) * tune.bank;
        craft.roll += (bank - craft.roll) * easeRate(dt, 5.0f);
        float vx = sinf(craft.yaw) * speed, vy = -cosf(craft.yaw) * speed;
        craft.x += vx * dt; craft.y += vy * dt;
        if (level > 0) {
            float room = fenced ? WF_EDGE + 1.0f : WF_EDGE;
            craft.x = clampf(craft.x, room, WORLD_SIZE - room);
            craft.y = clampf(craft.y, room, WORLD_SIZE - room);
        }
        if (level == 0) {
            float lap = craft.x < 0 ? WORLD_SIZE : craft.x >= WORLD_SIZE ? -WORLD_SIZE : 0;
            float turn = craft.y < 0 ? WORLD_SIZE : craft.y >= WORLD_SIZE ? -WORLD_SIZE : 0;
            if (lap != 0 || turn != 0) {
                craft.x += lap; craft.y += turn; focus.x += lap; focus.y += turn;
                trailCount = 0; fx.clear();
            }
        }
        if (craft.spin >= 0) {
            craft.spin += dt / tune.rollSeconds;
            if (craft.spin >= 1.0f) { craft.spin = -1; rollRest = tune.rollRest; }
        }
        float floorNow = groundAhead() + tune.clearance;
        floorZ += (floorNow - floorZ) * easeRate(dt, floorNow > floorZ ? 9.0f : 3.0f);
        altGoal = clampf(altGoal, floorZ, fmaxf(floorZ, tune.ceiling));
        float beforeZ = craft.z;
        craft.z += clampf((altGoal - craft.z) * easeRate(dt, 3.0f), -climbMax * dt, climbMax * dt);
        float hard = (float)::groundAt(*world, craft.x, craft.y) + tune.clearance * 0.6f;
        if (craft.z < hard) craft.z += (hard - craft.z) * easeRate(dt, 20.0f);
        climbRate += ((craft.z - beforeZ) / dt - climbRate) * easeRate(dt, 6.0f);
        craft.pitch += (clampf(climbRate / fmaxf(20.0f, tune.speed), -0.5f, 0.5f) - craft.pitch) * easeRate(dt, 4.0f);
        craft.vx = vx; craft.vy = vy; craft.vz = climbRate;

        feel.x = craft.x; feel.y = craft.y;
        if (city && shiftWay == 0) {
            bool firing = armed() && craft.spin < 0 && (input.trigger || holding);
            Outcome was = fight.outcome;
            fight.update(dt, real, *world, craft, firing);
            if (fight.outcome != was) {
                if (fight.outcome == Outcome::Lost) wreck = 0;
                else roll();
            }
        }
        if (wreck >= 0) {
            wreck += dt;
            if (!gone && wreck > tune.wreckSeconds) {
                gone = true; trailCount = 0;
                fx.blast(craft.x, craft.y, craft.z, 1.8f, false);
                fx.debris(craft.x, craft.y, craft.z, vx * 0.4f, vy * 0.4f, 10, 50);
            }
        }
        if (!gone && city && form >= 1.0f && (wreck >= 0 || fight.hull <= 3)) {
            smokeDue -= dt;
            if (smokeDue <= 0) {
                smokeDue = wreck >= 0 ? 0.03f : 0.08f;
                fx.smoke(craft.x - sinf(craft.yaw) * 8, craft.y + cosf(craft.yaw) * 8, craft.z, 0, 0, 6,
                         wreck >= 0 ? 2.4f : 1.6f, 1, (wreck >= 0 || fight.hull <= 1) ? 2 : 0);
                if (wreck >= 0) fx.smoke(craft.x, craft.y, craft.z, vx * 0.3f, vy * 0.3f, 2, 1.4f, 0.3f, 3);
            }
        }
        if (!gone && craft.z < WF_SKIM && worldMaterial(*world, craft.x, craft.y) < WATER_BELOW) {
            wakeDue -= dt;
            if (wakeDue <= 0) {
                wakeDue = 0.035f;
                float east = sinf(craft.yaw), south = -cosf(craft.yaw);
                float low = 1.0f - (craft.z - tune.clearance) / (WF_SKIM - tune.clearance);
                for (int side = -1; side <= 1; side += 2) {
                    float out = side * (10.0f + 12.0f * boost);
                    fx.smoke(craft.x - east * 5 - south * side * 3, craft.y - south * 5 + east * side * 3, 1.5f,
                             -south * out, east * out, 7 + 6 * low, 1.2f + low * 1.2f + boost * 0.6f, 0.5f + 0.4f * low, 1);
                }
            }
        }
        fx.update(dt, *world);

        glideStep(inChase, goal == 1 ? 1.0f : 0.0f, 4.6f / tune.viewSeconds, real);
        glideStep(inCockpit, goal == 2 ? 1.0f : 0.0f, 4.6f / tune.viewSeconds, real);
        frameCamera(dt, vx, vy);
        settle();

        float moved = (craft.x - trailX) * (craft.x - trailX) + (craft.y - trailY) * (craft.y - trailY);
        if (moved > TRAIL_GAP * TRAIL_GAP && !gone) {
            trailX = craft.x; trailY = craft.y;
            int wt = currentModelConst().wingtipCount;
            for (int side = 0; side < wt && side < 2; ++side) {
                Tip3 tp = wingtip(side);
                int o = trailHead * 4;
                trails[side][o] = tp.x; trails[side][o + 1] = tp.y; trails[side][o + 2] = tp.z; trails[side][o + 3] = time;
            }
            trailHead = (trailHead + 1) % TRAIL_POINTS;
            if (trailCount < TRAIL_POINTS) trailCount++;
        }
    }

    void drawTrails(Framebuffer& to) {
        int W = to.width, H = to.height;
        uint32_t* color = to.color.data();
        int16_t* zbuf = to.depth.data();
        const uint32_t* tones = world->palette.trail;
        int wt = currentModelConst().wingtipCount;
        for (int side = 0; side < wt && side < 2; ++side) {
            float* points = trails[side];
            Tip3 tp = wingtip(side);
            bool joined = project(cam, tp.x, tp.y, tp.z) && eyeDistance(cam) >= fadeNear;
            float fromX = cam.sx, fromY = cam.sy;
            for (int n = 0; n < trailCount; ++n) {
                int o = ((trailHead - 1 - n + TRAIL_POINTS * 2) % TRAIL_POINTS) * 4;
                float age = (time - points[o + 3]) / tune.trailSeconds;
                if (age >= 1.0f) break;
                if (!project(cam, points[o], points[o + 1], points[o + 2]) || eyeDistance(cam) < fadeNear) {
                    joined = false; continue;
                }
                float toX = cam.sx, toY = cam.sy;
                int steps = (int)ceilf(fmaxf(fabsf(toX - fromX), fabsf(toY - fromY)));
                if (joined && steps < 400) {
                    uint32_t tone = tones[age < 0.3f ? 0 : age < 0.65f ? 1 : 2];
                    float strength = (1.0f - age) * 16.0f;
                    int thick = cam.scale > 2.2f ? 2 : 1;
                    int16_t near = depth_pack(cam.depth - 1.0f);
                    int denom = steps ? steps : 1;
                    for (int i = 0; i <= steps; ++i) {
                        int x0 = jsround(fromX + ((toX - fromX) * i) / denom);
                        int y0 = jsround(fromY + ((toY - fromY) * i) / denom);
                        for (int y = y0; y < y0 + thick; ++y) {
                            for (int x = x0; x < x0 + thick; ++x) {
                                if (x < 0 || y < 0 || x >= W || y >= H) continue;
                                int at = y * W + x;
                                if (zbuf[at] < near) continue;
                                if (strength > (float)BAYER4[((y & 3) << 2) | (x & 3)]) color[at] = tone;
                            }
                        }
                    }
                }
                fromX = toX; fromY = toY; joined = true;
            }
        }
    }

    void stroke(Framebuffer& to, float x0, float y0, float x1, float y1, int16_t near, uint32_t tail, uint32_t head, int thick) {
        int W = to.width, H = to.height;
        int steps = imin(60, imax(1, (int)ceilf(fmaxf(fabsf(x1 - x0), fabsf(y1 - y0)))));
        for (int i = 0; i <= steps; ++i) {
            int px = jsround(x0 + ((x1 - x0) * i) / steps);
            int py = jsround(y0 + ((y1 - y0) * i) / steps);
            for (int y = py; y < py + thick; ++y) {
                for (int x = px; x < px + thick; ++x) {
                    if (x < 0 || y < 0 || x >= W || y >= H) continue;
                    int at = y * W + x;
                    if (to.depth[at] >= near) to.color[at] = i * 2 > steps ? head : tail;
                }
            }
        }
    }

    void drawStreaks(Framebuffer& to) {
        if (boost < 0.2f || gone) return;
        float east = sinf(craft.yaw), south = -cosf(craft.yaw);
        float lng = 5 + 16 * boost;
        float ink = boost * 11.0f;
        int cellX = (int)floorf(craft.x / WF_MOTES);
        int cellY = (int)floorf(craft.y / WF_MOTES);
        static const uint32_t STREAK = rgb(244, 250, 255);
        for (int j = -1; j <= 1; ++j) {
            for (int i = -1; i <= 1; ++i) {
                for (int m = 0; m < 2; ++m) {
                    float x = (cellX + i + hash2i(cellX + i + m * 31, cellY + j) / 255.0f) * WF_MOTES;
                    float y = (cellY + j + hash2i(cellX + i, cellY + j + m * 17 + 5) / 255.0f) * WF_MOTES;
                    float z = craft.z + (hash2i(cellX + i + m * 7, cellY + j + 9) / 255.0f - 0.5f) * 44;
                    if (!project(cam, x, y, z) || eyeDistance(cam) < 10) continue;
                    float x0 = cam.sx, y0 = cam.sy;
                    int16_t near = depth_pack(cam.depth - 1.0f);
                    if (!project(cam, x - east * lng, y - south * lng, z)) continue;
                    if (ink > (float)BAYER4[(((int)y0 & 3) << 2) | ((int)x0 & 3)])
                        stroke(to, cam.sx, cam.sy, x0, y0, near, STREAK, STREAK, 1);
                }
            }
        }
    }

    void drawShadow(Framebuffer& to, float x, float y, float z) {
        float drop = z - (float)::groundAt(*world, x, y);
        float sx = x + SUN_X * drop, sy = y + SUN_Y * drop;
        if (!project(cam, sx, sy, (float)::groundAt(*world, sx, sy))) return;
        float rx = 6.0f * cam.scale;
        float ry = rx * (cam.persp > 0 ? 0.5f : 0.8f);
        if (rx < 1.5f || rx > 30.0f) return;
        int cx = jsround(cam.sx), cy = jsround(cam.sy);
        int y0 = imax(0, (int)ceilf(cy - ry)), y1 = imin(to.height - 1, (int)floorf(cy + ry));
        int x0 = imax(0, (int)ceilf(cx - rx)), x1 = imin(to.width - 1, (int)floorf(cx + rx));
        for (int py = y0; py <= y1; ++py) {
            for (int px = x0; px <= x1; ++px) {
                float fx = (px - cx) / rx, fy = (py - cy) / ry;
                if (fx * fx + fy * fy > 1.0f) continue;
                int at = py * to.width + px;
                int diff = (int)to.depth[at] - (int)depth_pack(cam.depth);
                if (diff < 0) diff = -diff;
                if (diff < (int)depth_pack(6.0f))
                    to.color[at] = tintColor(to.color[at], 0.6f, 0.66f, 0.84f);
            }
        }
    }

    void drawPilots(Framebuffer& to) {
        for (int n = 0; n < DF_MOST; ++n) if (fight.pilots[n].state == 1) drawShadow(to, fight.pilots[n].x, fight.pilots[n].y, fight.pilots[n].z);
        for (int n = 0; n < DF_MOST; ++n) {
            const Pilot& pilot = fight.pilots[n];
            if (pilot.state == 0) continue;
            Pose foe = Pose();
            foe.x = pilot.x; foe.y = pilot.y; foe.z = pilot.z;
            foe.yaw = pilot.yaw; foe.roll = pilot.roll; foe.pitch = pilot.pitch;
            foe.thrust = pilot.state == 2 ? 0.0f : 0.5f;
            foe.solid = project(cam, pilot.x, pilot.y, pilot.z) ? clampf((eyeDistance(cam) - 10.0f) / 16.0f, 0.0f, 1.0f) : 0.0f;
            drawStack(to, cam, pilot.flash > 0 ? rivalHit : rival, foe, time + n);
        }
    }

    void drawShots(Framebuffer& to) {
        static const uint32_t ROUND_OURS[2] = {rgb(255,196,72), rgb(255,252,214)};
        static const uint32_t ROUND_THEIRS[2] = {rgb(255,70,96), rgb(255,206,214)};
        static const uint32_t MISSILE_OURS = rgb(246,248,255);
        static const uint32_t MISSILE_THEIRS = rgb(255,120,90);
        static const uint32_t MISSILE_FLAME = rgb(255,226,120);
        static const uint32_t WHITE = rgb(255,255,255);
        for (int o = 0; o < fight.shotCount * fight.shotSize; o += fight.shotSize) {
            if (fight.shots[o+6] <= 0 || !project(cam, fight.shots[o], fight.shots[o+1], fight.shots[o+2]) || eyeDistance(cam) < 6) continue;
            float x1 = cam.sx, y1 = cam.sy;
            int16_t near = depth_pack(cam.depth - 2.0f);
            int thick = cam.scale > 1.7f ? 2 : 1;
            if (!project(cam, fight.shots[o] - fight.shots[o+3] * 0.035f, fight.shots[o+1] - fight.shots[o+4] * 0.035f,
                         fight.shots[o+2] - fight.shots[o+5] * 0.035f)) continue;
            const uint32_t* tones = fight.shots[o+7] == 0 ? ROUND_OURS : ROUND_THEIRS;
            stroke(to, cam.sx, cam.sy, x1, y1, near, tones[0], tones[1], thick);
        }
        for (int kind = 0; kind < 2; ++kind) {
            if (kind == 0) {
                for (int n = 0; n < DF_MISSILES; ++n) {
                    const Missile& missile = fight.missiles[n];
                    if (!missile.on || !project(cam, missile.x, missile.y, missile.z) || eyeDistance(cam) < 6) continue;
                    float x1 = cam.sx, y1 = cam.sy;
                    int16_t near = depth_pack(cam.depth - 2.0f);
                    int thick = cam.scale > 1.4f ? 2 : 1;
                    if (!project(cam, missile.x - missile.fx * 6, missile.y - missile.fy * 6, missile.z - missile.fz * 6)) continue;
                    float x0 = cam.sx, y0 = cam.sy;
                    uint32_t body = MISSILE_OURS;
                    stroke(to, x0, y0, x1, y1, near, body, body, thick);
                    if (missile.age > FIGHT.missileDrop)
                        stroke(to, x0, y0, x0 - (x1 - x0) * 0.5f, y0 - (y1 - y0) * 0.5f, near, MISSILE_FLAME, MISSILE_FLAME, thick);
                }
            } else {
                for (int n = 0; n < DF_INBOUND; ++n) {
                    const Inbound& missile = fight.inbound[n];
                    if (!missile.on || !project(cam, missile.x, missile.y, missile.z) || eyeDistance(cam) < 6) continue;
                    float x1 = cam.sx, y1 = cam.sy;
                    int16_t near = depth_pack(cam.depth - 2.0f);
                    int thick = cam.scale > 1.4f ? 2 : 1;
                    if (!project(cam, missile.x - missile.fx * 6, missile.y - missile.fy * 6, missile.z - missile.fz * 6)) continue;
                    float x0 = cam.sx, y0 = cam.sy;
                    uint32_t body = (((int)(time * 12.0f)) & 1) == 0 ? WHITE : MISSILE_THEIRS;
                    stroke(to, x0, y0, x1, y1, near, body, body, thick);
                    stroke(to, x0, y0, x0 - (x1 - x0) * 0.5f, y0 - (y1 - y0) * 0.5f, near, MISSILE_FLAME, MISSILE_FLAME, thick);
                }
            }
        }
        if (fight.muzzle > 0.35f && !gone) {
            const NozzlePos& gun = plane.guns[fight.muzzleSide > 0 ? 1 : 0];
            float x = craft.x + (gun.a * axes.rx + (gun.b + 4) * axes.fx + gun.z * axes.ux);
            float y = craft.y + (gun.a * axes.ry + (gun.b + 4) * axes.fy + gun.z * axes.uy);
            float z = craft.z + (gun.a * axes.rz + (gun.b + 4) * axes.fz + gun.z * axes.uz);
            if (project(cam, x, y, z) && eyeDistance(cam) > 4) {
                int size = imax(1, jsround(cam.scale));
                int cx = jsround(cam.sx), cy = jsround(cam.sy);
                int16_t near = depth_pack(cam.depth - 3.0f);
                stroke(to, cx - size, cy, cx + size, cy, near, ROUND_OURS[1], ROUND_OURS[1], 1);
                stroke(to, cx, cy - size, cx, cy + size, near, ROUND_OURS[1], ROUND_OURS[1], 1);
            }
        }
    }

    Framebuffer& render() {
        // Software roll sheet is disabled to keep the cockpit view at 60 FPS on 3DS; the
        // attitude ball still shows the craft's bank.
        bool banked = false;
        Framebuffer& to = banked ? (Framebuffer&)sheet : fb;
        float cx = cam.cx, cy = cam.cy;
        if (banked) {
            fitSheet(sheet, fb.width, fb.height, cx, cy, viewRoll);
            cam.cx = sheet.cx; cam.cy = sheet.cy;
        }
        bool city = inCity();
        to.clearColor();
        Model& mdl = currentModel();
        caster.footprint = mdl.footprint.data();
        caster.width = mdl.width; caster.length = mdl.length; caster.pivotK = mdl.pivotK;
        caster.x = craft.x; caster.y = craft.y; caster.z = craft.z;
        caster.cosv = cosf(craft.yaw); caster.sinv = sinf(craft.yaw);
        caster.across = 1.0f / (fmaxf(0.3f, fabsf(cosf(pose.roll))) * pose.scale);
        caster.along = 1.0f / pose.scale;
        bool worldFilled = drawWorld(to, cam, *world, time, gone ? nullptr : &caster);
        if (!worldFilled) drawSky(to, cam, *world, fb.height * 0.7f);
        drawStreaks(to);
        if (!gone) drawTrails(to);
        fx.drawSmoke(to, cam);
        if (city) drawPilots(to);
        if (city) drawShots(to);
        fx.drawBlasts(to, cam);
        if (form == 0.0f || form == 1.0f) {
            drawStack(to, cam, city && fight.hurt < 0.09f ? planeHit : mdl, pose, time);
        } else {
            float solid = pose.solid, roll = pose.roll;
            pose.spread = 1.0f + 2.4f * sinf(PI_F * form);
            pose.roll = roll + PI_F * 2.0f * inOutF(form);
            pose.solid = solid * (1.0f - form);
            drawStack(to, cam, rocket, pose, time);
            pose.solid = solid * form;
            drawStack(to, cam, plane, pose, time);
            pose.solid = solid; pose.roll = roll; pose.spread = 1.0f;
        }
        if (banked) { cam.cx = cx; cam.cy = cy; pasteRolled(fb, sheet, cx, cy, viewRoll); }

        if (cover > 0 || feel.flash > 0) {
            uint32_t haze = world->palette.haze;
            float ink = cover * 17.0f;
            float lit = fminf(3.0f, feel.flash * 7.0f);
            int W = fb.width, H = fb.height;
            int litAmt = (int)(lit * 16.0f);
            if (litAmt > 0 || ink > 0.0f) {
                for (int y = 0; y < H; ++y) {
                    for (int x = 0, o = y * W; x < W; ++x, ++o) {
                        if (ink > 0.0f) {
                            // Level-change haze keeps its dithered mosaic look.
                            int grain = BAYER4[((y & 3) << 2) | (x & 3)];
                            if (ink > (float)grain) { fb.color[o] = haze; continue; }
                        }
                        // Hit/blast flash: soft white tint instead of a Bayer-dot grid.
                        if (litAmt > 0) fb.color[o] = mixColor(fb.color[o], 0xFFFFFFFFu, litAmt);
                    }
                }
            }
        }

        hud.city = city && fight.round > 0;
        hud.slow = slow;
        hud.roll = viewRoll;
        hud.seat = inCockpit.at;
        hud.time = time;
        hud.door.active = shiftWay == 0 && level < 2;
        if (hud.door.active) {
            hud.door.label = doors[level].label;
            hud.doorX = craft.x + doorGap(0);
            hud.doorY = craft.y + doorGap(1);
            hud.over = overDoor();
        } else hud.over = false;
        hud.fight = &fight;
        drawUnder(fb, cam, *world, hud);
        if (inCockpit.at > 0.4f) {
            gauges.speed = speed; gauges.altitude = craft.z; gauges.heading = craft.yaw;
            gauges.turn = clampf(craft.yawRate / tune.turnRate, -1.0f, 1.0f);
            gauges.climb = clampf(climbRate / (tune.speed * 0.5f), -1.0f, 1.0f);
            gauges.boost = boost; gauges.roll = viewRoll; gauges.pitch = craft.pitch;
            gauges.horizon = -(cam.zoom * cam.tilt) / cam.persp;
            gauges.low = craft.z - floorZ < 2.0f;
            gauges.rolling = craft.spin >= 0;
            gauges.idle = !handsOn;
            gauges.time = time;
            gauges.city = city && form >= 1.0f;
            gauges.wraps = level == 0;
            gauges.threat = fight.threatIn < 90;
            gauges.hull = fight.hull; gauges.hullMax = FIGHT.hull;
            gauges.score = fight.score;
            gauges.rails = fight.rails; gauges.railsMax = FIGHT.rails;
            int blips = 0;
            if (hud.door.active) {
                gauges.blips[0] = craft.x + doorGap(0);
                gauges.blips[1] = craft.y + doorGap(1);
                gauges.blips[2] = 4;
                blips = 1;
            }
            if (city) {
                for (int n = 0; n < DF_MOST && blips < 16; ++n) {
                    const Pilot& pilot = fight.pilots[n];
                    if (pilot.state != 1) continue;
                    gauges.blips[blips * 3] = pilot.x; gauges.blips[blips * 3 + 1] = pilot.y;
                    gauges.blips[blips * 3 + 2] = pilot.attacking ? 2 : 1;
                    blips++;
                }
                for (int n = 0; n < DF_INBOUND && blips < 16; ++n) {
                    const Inbound& missile = fight.inbound[n];
                    if (!missile.on) continue;
                    gauges.blips[blips * 3] = missile.x; gauges.blips[blips * 3 + 1] = missile.y;
                    gauges.blips[blips * 3 + 2] = 3;
                    blips++;
                }
            }
            gauges.blipCount = blips;
            cockpit.draw(fb, cam, *world, craft.x, craft.y, craft.yaw, gauges, (inCockpit.at - 0.4f) / 0.6f);
        }
        hud.level = level;
        hud.name = LEVELS[level].name;
        hud.noteId = feel.noteId; hud.noteN = feel.noteN; hud.noteAge = feel.noteAge;
        hud.canRestart = canRestart();
        hud.fight = &fight;
        hud.threatAngle = fight.threatFrom + craft.yaw - cam.heading;
        hud.sightOn = armed();
        if (hud.sightOn) {
            float ahead = fminf(140.0f, (float)imin(fb.width, fb.height) * 0.34f) * (1.0f - inChase.at) + 140.0f * inChase.at;
            hud.sightX = craft.x + sinf(craft.yaw) * ahead;
            hud.sightY = craft.y - cosf(craft.yaw) * ahead;
            hud.sightZ = craft.z;
        }
        drawHud(fb, cam, *world, hud);
        return fb;
    }

    void pointerMove(float x, float y) { input.x = x; input.y = y; input.pointing = true; input.idle = 0; input.byKeys = false; }
    void pointerLeave() { input.pointing = false; input.held = false; }
    void press() { input.held = true; input.heldFor = 0; }
    void release() {
        if (input.held && input.heldFor < tune.holdSeconds && !restart()) roll();
        input.held = false;
    }
    void setKeys(float turn, float climb, bool boostHeld) {
        input.turn = clampf(turn, -1.0f, 1.0f);
        input.climb = clampf(climb, -1.0f, 1.0f);
        input.boost = boostHeld;
        if (turn != 0.0f || climb != 0.0f) input.byKeys = true;
    }
    void setTrigger(bool held) {
        if (held && !input.trigger) restart();
        input.trigger = held;
    }
    bool missile() { return armed() ? fight.launch(craft) : false; }
    void setAssist(bool on) { fight.assist = on; }
    void nextView() { goal = (goal + 1) % 3; }
    void setView(int view) { goal = imax(0, imin(2, view)); }

    int viewIndex() const { return goal; }
    const char* viewName() const { return goal == 0 ? "TOP" : goal == 1 ? "CHASE" : "COCKPIT"; }
    const char* levelName() const { return LEVELS[level].name; }
    const char* shiftName() const { return shiftWay > 0 ? "down" : shiftWay < 0 ? "up" : "none"; }
    bool isArmed() const { return armed(); }
    bool canRestartNow() const { return canRestart(); }
    bool canDescendNow() const { return shiftWay == 0 && overDoor(); }
    bool canAscendNow() const { return shiftWay == 0 && level > 0; }
    int levelIndex() const { return level; }
    bool cityLevel() const { return inCity(); }
};
