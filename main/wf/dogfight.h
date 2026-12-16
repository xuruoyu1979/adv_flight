// Ported from worldfight/src/dogfight.js: enemy pilots, guns, missiles, waves and scoring.
#pragma once
#include "kit.h"
#include "world.h"
#include "state.h"
#include "camera.h"
#include "effects.h"

struct FightConstants {
    int waves[3] = {2, 3, 4};
    float waveGap = 2.6f;
    int enemyHull = 8;
    int hull = 8;
    float gunRate = 14;
    float gunSpeed = 430;
    float gunLife = 0.62f;
    float gunHelp = 0.07f;
    float hitRadius = 11;
    float hitHeight = 13;
    float lockRange = 430;
    float lockCone = 0.9f;
    float lockSeconds = 0.7f;
    int rails = 2;
    float railReload = 5;
    float missileDrop = 0.22f;
    float missileSpeed = 370;
    float missileTurn = 3.4f;
    float missileLife = 3.2f;
    int missileDamage = 8;
    float enemySpeed = 0.92f;
    float enemyTurn = 1.3f;
    float enemyShotSpeed = 300;
    float enemyShotLife = 1.1f;
    float enemyReach = 330;
    float enemyAim = 0.16f;
    int burst = 4;
    float burstGap = 0.11f;
    float burstRest = 1.1f;
    float playerRadius = 8;
    float playerHeight = 9;
    float inboundTurn = 2.4f;
    float inboundEdge = 120;
    int inboundDamage = 3;
    float parry = 0.6f;
    float slowSeconds = 0.9f;
    float counterOpen = 0.7f;
    int volley = 3;
    float volleyGap = 0.12f;
    int hitPoints = 5;
    int downPoints = 100;
    int evadePoints = 50;
    int wavePoints = 150;
    int winPoints = 300;
    int hullPoints = 25;
};
static constexpr FightConstants FIGHT{};

static constexpr int DF_SHOTS = 96;
static constexpr int DF_SHOT_F = 8;
static constexpr int DF_MISSILES = 6;
static constexpr int DF_INBOUND = 3;
static constexpr int DF_MOST = 4;
static constexpr int DF_TOTAL = 9;
static constexpr int DF_MARGIN = 120;

struct Pilot {
    float x=0, y=0, z=0, yaw=0, yawRate=0, roll=0, pitch=0, vx=0, vy=0, vz=0, speed=0;
    int hull=0;
    int state=0; // 0 absent, 1 flying, 2 falling
    float flash=0, breakFor=0;
    bool attacking=false;
    float turnIn=0;
    int burst=0;
    float due=0, rest=0;
    float missileIn=0;
    float wobble=0, cruise=0, smoke=0, breakTo=1;
    bool hunted=false;
};

struct Missile {
    bool on=false, sure=false;
    float x=0, y=0, z=0, fx=0, fy=0, fz=0, speed=0, age=0;
    int target=-1;
    float puff=0;
};

struct Inbound {
    bool on=false, lost=false;
    float lostFor=0, x=0, y=0, z=0, fx=0, fy=0, fz=0, speed=0, age=0;
    int from=-1;
    float puff=0;
};

enum class Outcome { Playing, Won, Lost };

struct Fight {
    Pilot pilots[DF_MOST];
    float shots[DF_SHOTS * DF_SHOT_F] = {};
    int shotCount = DF_SHOTS;
    int shotSize = DF_SHOT_F;
    Missile missiles[DF_MISSILES];
    Inbound inbound[DF_INBOUND];

    int hull = FIGHT.hull;
    int hullMax = FIGHT.hull;
    int score = 0, best = 0;
    int round = 0;
    Outcome outcome = Outcome::Playing;
    float overFor = 0;
    int wave = 0;
    int waveSize = 0;
    float waveDue = 0;
    int enemiesLeft = 0;
    int flying = 0, downed = 0, rounds = 0;
    int rails = FIGHT.rails;
    int railsMax = FIGHT.rails;
    int evades = 0;
    int lockOn = -1;
    float lockFor = 0;
    bool locked = false;
    float threatIn = 99, threatFrom = 0, counterFor = 0, hurt = 9;
    float muzzle = 0;
    int muzzleSide = 1;
    bool assist = false;

    int shotHead = 0;
    float gunDue = 0;
    int gunSide = 1;
    int railSide = 1;
    float railIn = 0;
    int volley = 0;
    float volleyDue = 0;
    int volleyAt = -1;
    int counterFoe = -1;
    float autoIn = 0;
    float clock = 0;
    const World* land = nullptr;
    float quiet = 0;

    Tune* tune = nullptr;
    Effects* fx = nullptr;
    Heard* heard = nullptr;
    Feel* feel = nullptr;

    void bind(Tune* t, Effects* e, Heard* h, Feel* f) { tune = t; fx = e; heard = h; feel = f; }

    static float ease(float dt, float rate) { return 1.0f - expf(-dt * rate); }
    static float wrapA(float a) { return a - PI_F * 2.0f * roundf(a / (PI_F * 2.0f)); }

    void clear() {
        for (int i = 0; i < DF_MOST; ++i) { pilots[i].hull = 0; pilots[i].state = 0; pilots[i].flash = 0; }
        for (int i = 0; i < DF_MISSILES; ++i) missiles[i].on = false;
        for (int i = 0; i < DF_INBOUND; ++i) inbound[i].on = false;
        memset(shots, 0, sizeof(shots));
        flying = 0; lockOn = -1; lockFor = 0; locked = false; threatIn = 99; muzzle = 0;
    }

    void begin(Craft& craft, const World& world) {
        land = &world;
        round++;
        hull = FIGHT.hull;
        score = 0;
        outcome = Outcome::Playing;
        overFor = 0;
        hurt = 9;
        wave = 0;
        waveDue = 0;
        enemiesLeft = DF_TOTAL;
        downed = 0;
        rails = FIGHT.rails;
        evades = 0;
        counterFor = 0;
        railIn = 0;
        volley = 0;
        quiet = 4;
        clear();
        spawnWave(craft);
    }

    void end() {
        clear();
        enemiesLeft = 0;
        waveDue = 0;
        waveSize = 0;
        outcome = Outcome::Playing;
    }

    void shoot(float x, float y, float z, float east, float south, float up, int whose) {
        int o = shotHead * DF_SHOT_F;
        shotHead = (shotHead + 1) % DF_SHOTS;
        shots[o] = x; shots[o+1] = y; shots[o+2] = z;
        shots[o+3] = east; shots[o+4] = south; shots[o+5] = up;
        shots[o+6] = whose == 0 ? FIGHT.gunLife : FIGHT.enemyShotLife;
        shots[o+7] = (float)whose;
    }

    bool launch(Craft& craft) {
        if (outcome != Outcome::Playing) return false;
        if (counterFor > 0 && volley == 0) {
            int at = (counterFoe >= 0 && pilots[counterFoe].state == 1) ? counterFoe : (locked ? lockOn : -1);
            if (at < 0) {
                float near = 1e9f;
                for (int n = 0; n < DF_MOST; ++n) {
                    if (pilots[n].state != 1) continue;
                    float far = hypotf(pilots[n].x - craft.x, pilots[n].y - craft.y);
                    if (far < near) { near = far; at = n; }
                }
            }
            if (at >= 0) {
                counterFor = 0;
                volley = FIGHT.volley;
                volleyDue = 0;
                volleyAt = at;
                return true;
            }
        }
        if (rails <= 0) { heard->empty++; return false; }
        if (rails == FIGHT.rails) railIn = FIGHT.railReload;
        rails--;
        railSide = -railSide;
        release(craft, locked ? lockOn : -1, railSide, false);
        return true;
    }

    bool enemyLaunch(int n, const Craft& craft) {
        if (n < 0 || n >= DF_MOST) return false;
        Pilot& pilot = pilots[n];
        Inbound* missile = nullptr;
        for (int i = 0; i < DF_INBOUND; ++i) if (!inbound[i].on) { missile = &inbound[i]; break; }
        if (!missile || pilot.state != 1) return false;
        float gx = craft.x - pilot.x, gy = craft.y - pilot.y, gz = craft.z - pilot.z;
        float far = hypotf(hypotf(gx, gy), gz);
        if (far == 0) far = 1;
        missile->on = true; missile->lost = false; missile->lostFor = 0;
        missile->x = pilot.x; missile->y = pilot.y; missile->z = pilot.z - 2;
        missile->fx = gx / far; missile->fy = gy / far; missile->fz = gz / far;
        missile->speed = pilot.speed + 40;
        missile->age = 0; missile->from = n; missile->puff = 0;
        heard->inbound++;
        return true;
    }

    void update(float dt, float real, const World& world, Craft& craft, bool firing) {
        land = &world;
        clock += dt;
        hurt += dt;
        if (quiet > 0) quiet -= dt;
        if (muzzle > 0) muzzle = fmaxf(0.0f, muzzle - dt * 14.0f);
        if (outcome != Outcome::Playing) overFor += real;
        bool playing = outcome == Outcome::Playing;
        if (playing && waveDue > 0) {
            waveDue -= dt;
            if (waveDue <= 0) { waveDue = 0; wave++; spawnWave(craft); }
        }
        if (rails < FIGHT.rails) {
            railIn -= dt;
            if (railIn <= 0) { rails++; railIn = FIGHT.railReload; heard->reload++; }
        }
        stepLock(dt, craft, playing);
        if (playing && firing) {
            gunDue -= dt;
            while (gunDue <= 0) { gunDue += 1.0f / FIGHT.gunRate; fireRound(craft); }
        } else gunDue = 0;
        if (counterFor > 0) counterFor -= real;
        if (volley > 0) {
            volleyDue -= real;
            if (volleyDue <= 0) {
                static const int sides[3] = {-1, 1, 0};
                release(craft, volleyAt, sides[(FIGHT.volley - volley) % 3], true);
                volley--;
                volleyDue = FIGHT.volleyGap;
            }
        }
        stepPilots(dt, world, craft, playing);
        stepShots(dt, world, craft, playing);
        stepMissiles(dt, world, craft);
        stepInbound(dt, world, craft);
        if (score > best) best = score;
    }

    void spawnWave(Craft& craft) {
        int count = FIGHT.waves[wave];
        waveSize = count;
        float inward = atan2f(WORLD_SIZE / 2.0f - craft.x, -(WORLD_SIZE / 2.0f - craft.y));
        float out = hypotf(WORLD_SIZE / 2.0f - craft.x, WORLD_SIZE / 2.0f - craft.y);
        float from = out > 230 ? inward : craft.yaw + wave * 2.2f;
        for (int n = 0; n < count; ++n) {
            Pilot& pilot = pilots[n];
            float way = from + (n - (count - 1) / 2.0f) * 0.75f;
            float far = 330 + (n & 1) * 70;
            pilot.x = clampf(craft.x + sinf(way) * far, DF_MARGIN, WORLD_SIZE - DF_MARGIN);
            pilot.y = clampf(craft.y - cosf(way) * far, DF_MARGIN, WORLD_SIZE - DF_MARGIN);
            if (hypotf(pilot.x - craft.x, pilot.y - craft.y) < 170) {
                pilot.x = WORLD_SIZE / 2.0f + cosf(n * 2.4f) * 130;
                pilot.y = WORLD_SIZE / 2.0f + sinf(n * 2.4f) * 130;
            }
            pilot.cruise = tune->altitude + (n - 1) * 9;
            pilot.z = fmaxf((float)groundAt(*land, pilot.x, pilot.y) + tune->clearance + 4, pilot.cruise);
            pilot.yaw = atan2f(craft.x - pilot.x, -(craft.y - pilot.y)) + ((n & 1) ? 0.7f : -0.7f);
            pilot.yawRate = 0; pilot.roll = 0; pilot.pitch = 0;
            pilot.speed = tune->speed * FIGHT.enemySpeed;
            pilot.vx = sinf(pilot.yaw) * pilot.speed;
            pilot.vy = -cosf(pilot.yaw) * pilot.speed;
            pilot.vz = 0;
            pilot.hull = FIGHT.enemyHull;
            pilot.state = 1; pilot.flash = 0; pilot.breakFor = 0;
            pilot.attacking = false;
            pilot.turnIn = 1 + n * 2.5f;
            pilot.burst = 0; pilot.rest = 1;
            pilot.missileIn = (wave == 0 ? 7 : 3) + n * 2.5f;
            pilot.wobble = n * 2.4f + 0.7f + wave;
            pilot.smoke = 0; pilot.hunted = false;
        }
        flying = count;
        heard->wave++;
        feel->note(3, wave + 1);
    }

    void stepLock(float dt, Craft& craft, bool playing) {
        float east = sinf(craft.yaw), south = -cosf(craft.yaw);
        int best = -1;
        float bestAim = FIGHT.lockCone;
        if (playing) {
            for (int n = 0; n < DF_MOST; ++n) {
                Pilot& pilot = pilots[n];
                if (pilot.state != 1) continue;
                float dx = pilot.x - craft.x, dy = pilot.y - craft.y, dz = (pilot.z - craft.z) * 0.6f;
                float far = hypotf(hypotf(dx, dy), dz);
                if (far > FIGHT.lockRange || far < 1) continue;
                float aim = (dx * east + dy * south) / far + (n == lockOn ? 0.05f : 0.0f);
                if (aim > bestAim) { bestAim = aim; best = n; }
            }
        }
        if (best != lockOn) { lockOn = best; lockFor = 0; }
        else if (best >= 0) {
            float before = lockFor;
            lockFor += dt;
            if (before < FIGHT.lockSeconds && lockFor >= FIGHT.lockSeconds) heard->lock++;
        }
        locked = lockOn >= 0 && lockFor >= FIGHT.lockSeconds;
        if (assist && playing && ((locked && rails > 0) || counterFor > 0)) {
            autoIn += dt;
            if (autoIn > 0.3f) { autoIn = 0; launch(craft); }
        } else autoIn = 0;
    }

    void fireRound(Craft& craft) {
        int side = gunSide;
        gunSide = -gunSide;
        float east = sinf(craft.yaw), south = -cosf(craft.yaw);
        float x = craft.x + east * 10 - south * side * 4;
        float y = craft.y + south * 10 + east * side * 4;
        float z = craft.z - 1;
        float up = craft.vz;
        Pilot* target = lockOn >= 0 ? &pilots[lockOn] : nullptr;
        if (target) {
            float ex = target->x - x, ey = target->y - y;
            float time = fmaxf(0.05f, hypotf(ex, ey) / FIGHT.gunSpeed);
            float off = wrapA(atan2f(ex + (target->vx - craft.vx) * time, -(ey + (target->vy - craft.vy) * time)) - craft.yaw);
            if (fabsf(off) < 0.3f) {
                float way = craft.yaw + clampf(off, -FIGHT.gunHelp, FIGHT.gunHelp);
                east = sinf(way); south = -cosf(way);
            }
            up = clampf((target->z + target->vz * time - z) / time, -FIGHT.gunSpeed * 0.4f, FIGHT.gunSpeed * 0.4f);
        }
        float stray = (hash2i(rounds, 77) - 127.5f) * 0.06f;
        shoot(x, y, z, east * FIGHT.gunSpeed + craft.vx - south * stray,
              south * FIGHT.gunSpeed + craft.vy + east * stray, up, 0);
        rounds++;
        muzzle = 1; muzzleSide = side;
        heard->shot++;
    }

    void release(Craft& craft, int target, int side, bool sure) {
        Missile* missile = &missiles[0];
        for (int i = 0; i < DF_MISSILES; ++i) {
            if (!missiles[i].on) { missile = &missiles[i]; break; }
            if (missiles[i].age > missile->age) missile = &missiles[i];
        }
        float east = sinf(craft.yaw), south = -cosf(craft.yaw);
        missile->on = true; missile->sure = sure;
        missile->x = craft.x - south * side * 12;
        missile->y = craft.y + east * side * 12;
        missile->z = craft.z - 1;
        missile->fx = east; missile->fy = south; missile->fz = 0;
        if (sure) {
            missile->fx -= south * side * 0.6f;
            missile->fy += east * side * 0.6f;
            missile->fz = side == 0 ? 0.75f : 0.4f;
            float size = hypotf(hypotf(missile->fx, missile->fy), missile->fz);
            missile->fx /= size; missile->fy /= size; missile->fz /= size;
        }
        missile->speed = hypotf(craft.vx, craft.vy);
        missile->age = 0; missile->target = target; missile->puff = 0;
        heard->launch++;
    }

    template <typename M>
    static void steer(M& m, float gx, float gy, float gz, float rate, float dt) {
        float far = hypotf(hypotf(gx, gy), gz);
        if (far == 0) far = 1;
        float off = acosf(clampf((m.fx * gx + m.fy * gy + m.fz * gz) / far, -1.0f, 1.0f));
        float share = off < 1e-4f ? 1.0f : fminf(1.0f, (rate * dt) / off);
        m.fx += (gx / far - m.fx) * share;
        m.fy += (gy / far - m.fy) * share;
        m.fz += (gz / far - m.fz) * share;
        float size = hypotf(hypotf(m.fx, m.fy), m.fz);
        if (size == 0) size = 1;
        m.fx /= size; m.fy /= size; m.fz /= size;
    }

    static bool wetAt(const World& world, float x, float y) {
        return worldMaterial(world, x, y) < WATER_BELOW;
    }

    void stepPilots(float dt, const World& world, Craft& craft, bool playing) {
        float base = tune->speed * FIGHT.enemySpeed;
        float mine = hypotf(craft.vx, craft.vy);
        bool armed = playing && quiet <= 0;
        int mostAttackers = wave + 1;
        int mostInbound = imin(DF_INBOUND, wave + 1);
        int attackers = 0, incoming = 0;
        for (int i = 0; i < DF_MOST; ++i) if (pilots[i].state == 1 && pilots[i].attacking) attackers++;
        for (int i = 0; i < DF_INBOUND; ++i) if (inbound[i].on && !inbound[i].lost) incoming++;
        int flyingCount = 0;
        for (int n = 0; n < DF_MOST; ++n) {
            Pilot& pilot = pilots[n];
            if (pilot.flash > 0) pilot.flash -= dt;
            if (pilot.state == 2) { fall(pilot, dt, world); continue; }
            if (pilot.state != 1) continue;
            flyingCount++;
            float dx = craft.x - pilot.x, dy = craft.y - pilot.y;
            float far = hypotf(dx, dy);
            if (far == 0) far = 1;
            float chance = hash2i(n * 31 + 7, (int)(clock * 10.0f)) / 255.0f;
            if (!pilot.attacking || far < 460) pilot.turnIn -= dt;
            if (!armed) {
                if (pilot.attacking) attackers--;
                pilot.attacking = false;
            } else if (pilot.turnIn <= 0) {
                if (pilot.attacking) {
                    pilot.attacking = false; attackers--; pilot.turnIn = 2 + chance * 2;
                } else if (attackers < mostAttackers) {
                    pilot.attacking = true; attackers++; pilot.turnIn = 10 + chance * 5;
                } else pilot.turnIn = 1;
            }
            float toPlayer = wrapA(atan2f(dx, -dy) - pilot.yaw);
            float want = 0.5f * sinf(clock * 0.23f + pilot.wobble) + 0.3f * sinf(clock * 0.61f + pilot.wobble * 2.1f);
            float speed = base;
            bool aimed = false;
            float time = far / FIGHT.enemyShotSpeed;
            float ax = dx + craft.vx * time, ay = dy + craft.vy * time, az = craft.z + craft.vz * time - pilot.z;
            if (pilot.attacking) {
                float toAim = wrapA(atan2f(ax, -ay) - pilot.yaw);
                want = far < 70 ? (toPlayer > 0 ? -1.0f : 1.0f) : clampf(toAim * 1.8f, -1.0f, 1.0f);
                speed = far > 420 ? fmaxf(base * 1.5f, mine * 1.7f) : far > 160 ? fmaxf(base, mine * 1.1f) : mine * 0.9f;
                aimed = far < FIGHT.enemyReach && far > 90 && fabsf(toAim) < FIGHT.enemyAim && fabsf(az) < 20 + far * 0.3f;
            } else if (far > 520) want = clampf(toPlayer * 1.3f, -1.0f, 1.0f);
            else if (far < 80) want = toPlayer > 0 ? -0.9f : 0.9f;
            float cx = WORLD_SIZE / 2.0f - pilot.x, cy = WORLD_SIZE / 2.0f - pilot.y;
            if (fmaxf(fabsf(cx), fabsf(cy)) > WORLD_SIZE / 2.0f - DF_MARGIN)
                want = clampf(wrapA(atan2f(cx, -cy) - pilot.yaw) * 2.0f, -1.0f, 1.0f);
            if ((lockOn == n && lockFor > 0.25f) || pilot.hunted) {
                want = sinf(clock * 3.1f + pilot.wobble) > 0 ? 1.0f : -1.0f;
                speed *= 1.15f;
            }
            if (pilot.breakFor > 0) {
                pilot.breakFor -= dt; want = pilot.breakTo; speed *= 1.2f;
            }
            pilot.hunted = false;
            pilot.yawRate += (want * FIGHT.enemyTurn - pilot.yawRate) * ease(dt, 2.8f);
            pilot.yaw += pilot.yawRate * dt;
            pilot.roll += (clampf(pilot.yawRate / FIGHT.enemyTurn, -1.0f, 1.0f) * tune->bank - pilot.roll) * ease(dt, 5.0f);
            pilot.speed += (speed - pilot.speed) * ease(dt, 1.5f);
            float east = sinf(pilot.yaw), south = -cosf(pilot.yaw);
            pilot.vx = east * pilot.speed; pilot.vy = south * pilot.speed;
            pilot.x = clampf(pilot.x + pilot.vx * dt, 8, WORLD_SIZE - 8);
            pilot.y = clampf(pilot.y + pilot.vy * dt, 8, WORLD_SIZE - 8);
            float floor = fmaxf((float)groundAt(world, pilot.x, pilot.y),
                                (float)groundAt(world, pilot.x + east * 30, pilot.y + south * 30)) + tune->clearance;
            float before = pilot.z;
            pilot.z += clampf((fmaxf(floor + 4, pilot.attacking ? craft.z : pilot.cruise) - pilot.z) * ease(dt, 2.0f), -40 * dt, 40 * dt);
            if (pilot.z < floor) pilot.z = floor;
            pilot.vz = (pilot.z - before) / dt;
            pilot.pitch += (clampf(pilot.vz / fmaxf(20.0f, pilot.speed), -0.5f, 0.5f) - pilot.pitch) * ease(dt, 4.0f);

            pilot.rest -= dt;
            pilot.missileIn -= dt;
            if (!armed) pilot.burst = 0;
            else {
                if (aimed && pilot.rest <= 0 && pilot.burst == 0) { pilot.burst = FIGHT.burst; pilot.due = 0; }
                if (pilot.burst > 0) {
                    pilot.due -= dt;
                    if (pilot.due <= 0) {
                        float reach = hypotf(hypotf(ax, ay), az);
                        if (reach == 0) reach = 1;
                        float stray = (hash2i(n + pilot.burst * 5, (int)(clock * 30.0f)) - 127.5f) * 0.05f;
                        shoot(pilot.x + east * 10, pilot.y + south * 10, pilot.z,
                              (ax / reach) * FIGHT.enemyShotSpeed - south * stray,
                              (ay / reach) * FIGHT.enemyShotSpeed + east * stray,
                              (az / reach) * FIGHT.enemyShotSpeed, 1);
                        heard->foeShot++;
                        pilot.due = FIGHT.burstGap;
                        if (--pilot.burst == 0) pilot.rest = FIGHT.burstRest * (wave == 0 ? 2.0f : 1.0f) + chance * 0.8f;
                    }
                }
                if (pilot.attacking && pilot.missileIn <= 0 && far > 170 && far < 480 &&
                    fabsf(toPlayer) < 0.5f && incoming < mostInbound) {
                    if (enemyLaunch(n, craft)) incoming++;
                    pilot.missileIn = 5 + chance * 4;
                }
            }
            if (pilot.hull <= FIGHT.enemyHull / 2) {
                pilot.smoke -= dt;
                if (pilot.smoke <= 0) {
                    pilot.smoke = 0.07f;
                    fx->smoke(pilot.x - east * 8, pilot.y - south * 8, pilot.z, 0, 0, 5, 1.7f, 0.9f, pilot.hull <= 2 ? 2 : 0);
                }
            }
        }
        flying = flyingCount;
    }

    void fall(Pilot& pilot, float dt, const World& world) {
        pilot.vz -= 80 * dt;
        float drag = expf(-dt * 0.35f);
        pilot.vx *= drag; pilot.vy *= drag;
        pilot.x = clampf(pilot.x + pilot.vx * dt, 4, WORLD_SIZE - 4);
        pilot.y = clampf(pilot.y + pilot.vy * dt, 4, WORLD_SIZE - 4);
        pilot.z += pilot.vz * dt;
        pilot.pitch += (-1 - pilot.pitch) * ease(dt, 1.5f);
        pilot.roll += 3.6f * dt;
        pilot.smoke -= dt;
        if (pilot.smoke <= 0) {
            pilot.smoke = 0.035f;
            fx->smoke(pilot.x, pilot.y, pilot.z, 0, 0, 7, 2.3f, 1.3f, 2);
            fx->smoke(pilot.x, pilot.y, pilot.z, pilot.vx * 0.3f, pilot.vy * 0.3f, 2, 1.4f, 0.35f, 3);
        }
        float floor = (float)groundAt(world, pilot.x, pilot.y);
        if (pilot.z <= floor + 1.5f) {
            fx->blast(pilot.x, pilot.y, floor + 1, 1.5f, wetAt(world, pilot.x, pilot.y));
            pilot.state = 0;
        }
    }

    void hitFoe(int n, int damage) {
        Pilot& pilot = pilots[n];
        if (pilot.state != 1) return;
        pilot.hull = imax(0, pilot.hull - damage);
        pilot.flash = 0.12f;
        if (pilot.breakFor <= 0) {
            pilot.breakFor = 0.8f;
            pilot.breakTo = (hash2i(n, (int)(clock * 10.0f)) & 1) ? 1 : -1;
        }
        score += FIGHT.hitPoints;
        heard->hit++;
        fx->debris(pilot.x, pilot.y, pilot.z, pilot.vx * 0.5f, pilot.vy * 0.5f, 3, 20);
        fx->sparks(pilot.x, pilot.y, pilot.z);
        if (pilot.hull > 0) return;
        pilot.state = 2;
        pilot.vz = 16;
        pilot.attacking = false;
        enemiesLeft--;
        downed++;
        score += FIGHT.downPoints;
        heard->down++;
        fx->blast(pilot.x, pilot.y, pilot.z, 1.2f, false);
        fx->debris(pilot.x, pilot.y, pilot.z, pilot.vx * 0.4f, pilot.vy * 0.4f, 7, 40);
        feel->note(6, 0);
        if (lockOn == n) { lockOn = -1; lockFor = 0; locked = false; }
        for (int i = 0; i < DF_MISSILES; ++i) if (missiles[i].target == n) missiles[i].target = -1;
        int fly = 0;
        for (int i = 0; i < DF_MOST; ++i) if (pilots[i].state == 1) fly++;
        if (enemiesLeft == 0) {
            outcome = Outcome::Won;
            overFor = 0;
            score += FIGHT.winPoints + hull * FIGHT.hullPoints;
            feel->slow = fmaxf(feel->slow, 0.8f);
            heard->win++;
        } else if (fly == 0) {
            waveDue = FIGHT.waveGap;
            score += FIGHT.wavePoints;
            feel->slow = fmaxf(feel->slow, 0.5f);
            feel->note(4, 0);
            heard->clear++;
        }
    }

    void hitPlayer(int damage, Craft& craft) {
        if (outcome != Outcome::Playing) return;
        if (damage == 1 && hurt < 0.14f) return;
        hull = imax(0, hull - damage);
        hurt = 0;
        feel->shake = fmaxf(feel->shake, damage > 1 ? 1.0f : 0.5f);
        feel->flash = fmaxf(feel->flash, damage > 1 ? 0.5f : 0.22f);
        heard->hurt++;
        fx->debris(craft.x, craft.y, craft.z, craft.vx * 0.6f, craft.vy * 0.6f, 4, 24);
        if (hull > 0) return;
        outcome = Outcome::Lost;
        overFor = 0;
        lockOn = -1;
        locked = false;
        feel->slow = fmaxf(feel->slow, 0.9f);
        heard->lose++;
    }

    bool passes(int o, float px, float py, float pz, float tx, float ty, float tz, float radius, float height) {
        float dx = shots[o] - px, dy = shots[o+1] - py;
        float size = dx * dx + dy * dy;
        float share = size > 0 ? clampf(((tx - px) * dx + (ty - py) * dy) / size, 0.0f, 1.0f) : 0.0f;
        float nx = px + dx * share - tx;
        float ny = py + dy * share - ty;
        return nx * nx + ny * ny < radius * radius && fabsf(pz + (shots[o+2] - pz) * share - tz) < height;
    }

    void stepShots(float dt, const World& world, Craft& craft, bool playing) {
        for (int n = 0; n < DF_SHOTS; ++n) {
            int o = n * DF_SHOT_F;
            if (shots[o+6] <= 0) continue;
            shots[o+6] -= dt;
            float px = shots[o], py = shots[o+1], pz = shots[o+2];
            shots[o] += shots[o+3] * dt;
            shots[o+1] += shots[o+4] * dt;
            shots[o+2] += shots[o+5] * dt;
            if (shots[o+7] == 1) {
                if (playing && craft.spin < 0 && passes(o, px, py, pz, craft.x, craft.y, craft.z, FIGHT.playerRadius, FIGHT.playerHeight)) {
                    shots[o+6] = 0;
                    hitPlayer(1, craft);
                    continue;
                }
            } else {
                bool struck = false;
                for (int i = 0; i < DF_MOST && !struck; ++i) {
                    if (pilots[i].state != 1 || !passes(o, px, py, pz, pilots[i].x, pilots[i].y, pilots[i].z, FIGHT.hitRadius, FIGHT.hitHeight)) continue;
                    hitFoe(i, 1);
                    struck = true;
                }
                if (struck) { shots[o+6] = 0; continue; }
            }
            float floor = (float)groundAt(world, shots[o], shots[o+1]);
            if (shots[o+2] <= floor) {
                fx->smoke(shots[o], shots[o+1], floor + 1, 0, 0, 8, 1.3f, 0.4f, wetAt(world, shots[o], shots[o+1]) ? 1 : 4);
                shots[o+6] = 0;
            }
        }
    }

    void stepMissiles(float dt, const World& world, Craft& craft) {
        for (int mi = 0; mi < DF_MISSILES; ++mi) {
            Missile& m = missiles[mi];
            if (!m.on) continue;
            m.age += dt;
            if (m.age < (m.sure ? 0.04f : FIGHT.missileDrop)) m.z -= 24 * dt;
            else {
                m.speed = fminf(FIGHT.missileSpeed * (m.sure ? 1.25f : 1.0f), m.speed + 560 * dt);
                Pilot* target = (m.target >= 0 && pilots[m.target].state == 1) ? &pilots[m.target] : nullptr;
                if (target) {
                    target->hunted = true;
                    float far = hypotf(hypotf(target->x - m.x, target->y - m.y), target->z - m.z);
                    if (far < 10 + m.speed * dt) {
                        m.on = false;
                        fx->blast(target->x, target->y, target->z, 0.8f, false);
                        hitFoe(m.target, FIGHT.missileDamage);
                        continue;
                    }
                    float time = (far / m.speed) * 0.7f;
                    steer(m, target->x + target->vx * time - m.x, target->y + target->vy * time - m.y,
                          target->z + target->vz * time - m.z, m.sure ? 7.0f : FIGHT.missileTurn, dt);
                }
                m.puff -= dt;
                if (m.puff <= 0) {
                    m.puff = 0.02f;
                    fx->smoke(m.x - m.fx * 3, m.y - m.fy * 3, m.z - m.fz * 3, 0, 0, 1, 1.2f, 0.7f, 1);
                }
            }
            m.x += m.fx * m.speed * dt; m.y += m.fy * m.speed * dt; m.z += m.fz * m.speed * dt;
            float floor = (float)groundAt(world, m.x, m.y);
            if (m.z <= floor + 1 || m.age > FIGHT.missileLife) {
                m.on = false;
                fx->blast(m.x, m.y, fmaxf(m.z, floor + 1), 0.7f, m.z <= floor + 1 && wetAt(world, m.x, m.y));
            }
        }
    }

    void stepInbound(float dt, const World& world, Craft& craft) {
        threatIn = 99;
        float mine = hypotf(craft.vx, craft.vy);
        for (int i = 0; i < DF_INBOUND; ++i) {
            Inbound& missile = inbound[i];
            if (!missile.on) continue;
            missile.age += dt;
            missile.speed = fminf(fmaxf(tune->speed * 1.2f, mine) + FIGHT.inboundEdge, missile.speed + 220 * dt);
            float gx = craft.x - missile.x, gy = craft.y - missile.y, gz = craft.z - missile.z;
            float far = hypotf(hypotf(gx, gy), gz);
            if (far == 0) far = 1;
            if (!missile.lost && outcome != Outcome::Playing) missile.lost = true;
            if (!missile.lost) {
                steer(missile, gx, gy, gz, FIGHT.inboundTurn, dt);
                float closing = fmaxf(50.0f, missile.speed - (craft.vx * gx + craft.vy * gy + craft.vz * gz) / far);
                if (far / closing < threatIn) {
                    threatIn = far / closing;
                    threatFrom = wrapA(atan2f(-gx, gy) - craft.yaw);
                }
                if (far < 8 + closing * dt) {
                    if (craft.spin >= 0 && craft.spin <= FIGHT.parry) {
                        missile.lost = true; missile.lostFor = 0;
                        float flat = hypotf(missile.fx, missile.fy);
                        if (flat == 0) flat = 1;
                        float px = -missile.fy / flat, py = missile.fx / flat;
                        float side = ((missile.x - craft.x) * px + (missile.y - craft.y) * py >= 0) ? 1.0f : -1.0f;
                        missile.x = craft.x - missile.fx * 14 + px * side * 10;
                        missile.y = craft.y - missile.fy * 14 + py * side * 10;
                        missile.z = craft.z + 2;
                        missile.fz *= 0.3f;
                        evades++;
                        score += FIGHT.evadePoints;
                        counterFor = FIGHT.slowSeconds + FIGHT.counterOpen;
                        counterFoe = missile.from;
                        feel->slow = fmaxf(feel->slow, FIGHT.slowSeconds);
                        feel->note(5, 0);
                        heard->evade++;
                    } else {
                        missile.on = false;
                        fx->blast(craft.x, craft.y, craft.z, 1.0f, false);
                        hitPlayer(FIGHT.inboundDamage, craft);
                        continue;
                    }
                }
            } else {
                missile.lostFor += dt;
                if (missile.lostFor > 0.6f) {
                    missile.on = false;
                    fx->blast(missile.x, missile.y, missile.z, 0.8f, false);
                    continue;
                }
            }
            missile.puff -= dt;
            if (missile.puff <= 0) {
                missile.puff = 0.025f;
                fx->smoke(missile.x - missile.fx * 3, missile.y - missile.fy * 3, missile.z - missile.fz * 3, 0, 0, 1, 1.2f, 0.6f, 0);
            }
            missile.x += missile.fx * missile.speed * dt;
            missile.y += missile.fy * missile.speed * dt;
            missile.z += missile.fz * missile.speed * dt;
            float floor = (float)groundAt(world, missile.x, missile.y);
            if (missile.z <= floor + 1 || missile.age > 8) {
                missile.on = false;
                fx->blast(missile.x, missile.y, fmaxf(missile.z, floor + 1), 0.8f, missile.z <= floor + 1 && wetAt(world, missile.x, missile.y));
            }
        }
    }
};
