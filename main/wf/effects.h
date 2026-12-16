// Ported from worldfight/src/effects.js: smoke puffs, sparks, debris, blasts.
#pragma once
#include "kit.h"
#include "camera.h"
#include "world.h"
#include "state.h"

struct Effects {
    static constexpr int PUFFS = 240;
    static constexpr int PUFF_F = 10;
    static constexpr int BITS = 72;
    static constexpr int BIT_F = 8;
    static constexpr float BIT_LIFE = 1.7f;
    static constexpr int BLASTS = 8;
    static constexpr int BLAST_F = 6;

    float puffs[PUFFS * PUFF_F] = {};
    float bits[BITS * BIT_F] = {};
    float blasts[BLASTS * BLAST_F] = {};
    int puffHead = 0, bitHead = 0, blastHead = 0;
    float time = 0;
    int made = 0;
    Heard* heard = nullptr;
    Feel* feel = nullptr;

    uint32_t tones[6][3];
    uint32_t bitTones[3];
    uint32_t fire[5], splash[5];

    Effects() {
        const int T[6][3][3] = {
            {{206,210,220},{164,170,184},{126,132,148}},
            {{255,255,255},{228,238,248},{198,216,238}},
            {{82,76,82},{58,56,64},{42,42,52}},
            {{255,240,160},{255,166,62},{206,76,40}},
            {{214,196,160},{186,168,136},{158,144,122}},
            {{255,252,214},{255,224,120},{255,170,60}},
        };
        for (int k = 0; k < 6; ++k)
            for (int t = 0; t < 3; ++t) tones[k][t] = rgb(T[k][t][0], T[k][t][1], T[k][t][2]);
        bitTones[0] = rgb(44,48,64); bitTones[1] = rgb(222,226,234); bitTones[2] = rgb(255,176,64);
        const int F[5][3] = {{255,252,232},{255,226,120},{255,152,48},{226,78,34},{86,62,66}};
        const int S[5][3] = {{255,255,255},{226,246,255},{170,220,244},{112,184,228},{78,150,210}};
        for (int i = 0; i < 5; ++i) { fire[i] = rgb(F[i][0],F[i][1],F[i][2]); splash[i] = rgb(S[i][0],S[i][1],S[i][2]); }
        clear();
    }

    void init(Heard* h, Feel* f) { heard = h; feel = f; clear(); }

    void clear() {
        for (int o = 6; o < PUFFS * PUFF_F; o += PUFF_F) puffs[o] = -1e9f;
        for (int o = 6; o < BITS * BIT_F; o += BIT_F) bits[o] = -1e9f;
        for (int o = 3; o < BLASTS * BLAST_F; o += BLAST_F) blasts[o] = -1e9f;
    }

    void smoke(float x, float y, float z, float east, float south, float up, float size, float life, float kind) {
        int o = puffHead * PUFF_F;
        puffHead = (puffHead + 1) % PUFFS;
        puffs[o] = x; puffs[o+1] = y; puffs[o+2] = z;
        puffs[o+3] = east; puffs[o+4] = south; puffs[o+5] = up;
        puffs[o+6] = time; puffs[o+7] = life; puffs[o+8] = size; puffs[o+9] = kind;
        made++;
    }

    void sparks(float x, float y, float z) {
        for (int n = 0; n < 4; ++n) {
            float way = (hash2i(made, n * 13) / 255.0f) * PI_F * 2.0f;
            float out = 30.0f + hash2i(made, n * 7 + 3) * 0.3f;
            smoke(x, y, z, sinf(way) * out, -cosf(way) * out, 20.0f + hash2i(n, made) * 0.2f, 0.8f, 0.22f, 5);
        }
    }

    void debris(float x, float y, float z, float east, float south, int count, float force) {
        for (int n = 0; n < count; ++n) {
            int o = bitHead * BIT_F;
            bitHead = (bitHead + 1) % BITS;
            float way = (hash2i(made + n * 53, 9) / 255.0f) * PI_F * 2.0f;
            float out = force * (0.4f + hash2i(n * 29 + 5, made) / 255.0f);
            bits[o] = x; bits[o+1] = y; bits[o+2] = z;
            bits[o+3] = east + sinf(way) * out;
            bits[o+4] = south - cosf(way) * out;
            bits[o+5] = 18.0f + hash2i(n * 13, made + 1) * 0.25f;
            bits[o+6] = time;
            bits[o+7] = (float)(hash2i(n, made + 7) % 3);
        }
        made += count;
    }

    void blast(float x, float y, float z, float size, bool wet) {
        int o = blastHead * BLAST_F;
        blastHead = (blastHead + 1) % BLASTS;
        blasts[o] = x; blasts[o+1] = y; blasts[o+2] = z;
        blasts[o+3] = time; blasts[o+4] = size; blasts[o+5] = wet ? 1.0f : 0.0f;
        float near = clampf(1.0f - hypotf(x - feel->x, y - feel->y) / 460.0f, 0.0f, 1.0f);
        feel->shake = fmaxf(feel->shake, 0.45f * size * near);
        feel->flash = fmaxf(feel->flash, 0.22f * size * near);
        if (wet) heard->splash++; else heard->blast++;
        for (int n = 0; n < 6; ++n) {
            float way = (n / 6.0f) * PI_F * 2.0f + hash2i(made, n) * 0.02f;
            float out = (10.0f + hash2i(n * 23 + 3, made) * 0.1f) * size;
            if (wet) smoke(x, y, z + 1, sinf(way) * out * 2, -cosf(way) * out * 2, 26 * size, 2.2f * size, 0.9f, 1);
            else smoke(x, y, z + 2, sinf(way) * out, -cosf(way) * out, 9 + n * 2, 3 * size, 1.1f + n * 0.12f, (n & 1) ? 2 : 0);
        }
        debris(x, y, z + 2, 0, 0, (int)roundf(6 * size), 60);
    }

    void update(float dt, const World& world) {
        time += dt;
        float drag = expf(-dt * 2.2f);
        for (int o = 0; o < PUFFS * PUFF_F; o += PUFF_F) {
            if (time - puffs[o+6] >= puffs[o+7]) continue;
            puffs[o] += puffs[o+3] * dt; puffs[o+1] += puffs[o+4] * dt; puffs[o+2] += puffs[o+5] * dt;
            puffs[o+3] *= drag; puffs[o+4] *= drag; puffs[o+5] *= drag;
        }
        for (int o = 0; o < BITS * BIT_F; o += BIT_F) {
            if (time - bits[o+6] >= BIT_LIFE) continue;
            bits[o+5] -= 120.0f * dt;
            bits[o] += bits[o+3] * dt; bits[o+1] += bits[o+4] * dt; bits[o+2] += bits[o+5] * dt;
            if (bits[o+2] <= (float)groundAt(world, bits[o], bits[o+1])) bits[o+6] = -1e9f;
        }
    }

    void drawSmoke(Framebuffer& to, Camera& cam) {
        int W = to.width, H = to.height;
        uint32_t* color = to.color.data();
        int16_t* zbuf = to.depth.data();
        for (int o = 0; o < PUFFS * PUFF_F; o += PUFF_F) {
            float age = (time - puffs[o+6]) / puffs[o+7];
            if (age >= 1.0f || age < 0.0f || !project(cam, puffs[o], puffs[o+1], puffs[o+2]) || eyeDistance(cam) < 12) continue;
            int kind = (int)puffs[o+9];
            const uint32_t* tn = tones[kind];
            float radius = fminf(26.0f, puffs[o+8] * (kind == 5 ? 1.0f : 0.7f + 1.1f * age) * cam.scale);
            float ink = (1.0f - age) * (kind == 1 ? 12.0f : 15.0f);
            int inkMax = (int)ceilf(ink) - 1;
            int tone = age < 0.3f ? 0 : age < 0.65f ? 1 : 2;
            int cx = jsround(cam.sx), cy = jsround(cam.sy);
            int16_t near = depth_pack(cam.depth - 2.0f);
            int reach = (int)ceilf(radius);
            int rad2 = (int)(radius * radius + 0.3f);
            float darkBelow = radius * 0.35f;
            int y0 = imax(0, cy - reach), y1 = imin(H - 1, cy + reach);
            int x0 = imax(0, cx - reach), x1 = imin(W - 1, cx + reach);
            for (int y = y0; y <= y1; ++y) {
                int dy = y - cy;
                int dy2 = dy * dy;
                int rowOff = y * W;
                int bayerRow = (y & 3) << 2;
                bool useDark = (float)dy > darkBelow && tone < 2;
                for (int x = x0; x <= x1; ++x) {
                    int dx = x - cx;
                    if (dx * dx + dy2 > rad2) continue;
                    int at = rowOff + x;
                    if (zbuf[at] < near || inkMax < BAYER4[bayerRow | (x & 3)]) continue;
                    color[at] = tn[useDark ? tone + 1 : tone];
                }
            }
        }
    }

    void drawBlasts(Framebuffer& to, Camera& cam) {
        int W = to.width, H = to.height;
        uint32_t* color = to.color.data();
        int16_t* zbuf = to.depth.data();
        for (int o = 0; o < BLASTS * BLAST_F; o += BLAST_F) {
            float size = blasts[o+4];
            float age = (time - blasts[o+3]) / (0.5f * size + 0.1f);
            if (age >= 1.0f || age < 0.0f || !project(cam, blasts[o], blasts[o+1], blasts[o+2]) || eyeDistance(cam) < 6) continue;
            const uint32_t* tn = blasts[o+5] == 1.0f ? splash : fire;
            float radius = fminf(48.0f, size * (4.0f + 15.0f * (1.0f - (1.0f - age) * (1.0f - age))) * cam.scale);
            float ink = (1.0f - age * age) * 18.0f;
            int inkMax = (int)ceilf(ink) - 1;
            int cx = jsround(cam.sx), cy = jsround(cam.sy);
            int16_t near = depth_pack(cam.depth - 8.0f);
            int reach = (int)ceilf(radius);
            int rad2 = (int)(radius * radius);
            float invR = 1.0f / radius;
            int y0 = imax(0, cy - reach), y1 = imin(H - 1, cy + reach);
            int x0 = imax(0, cx - reach), x1 = imin(W - 1, cx + reach);
            for (int y = y0; y <= y1; ++y) {
                int dy = y - cy;
                int dy2 = dy * dy;
                int rowOff = y * W;
                int bayerRow = (y & 3) << 2;
                for (int x = x0; x <= x1; ++x) {
                    int dx = x - cx;
                    int d2 = dx * dx + dy2;
                    if (d2 > rad2) continue;
                    int at = rowOff + x;
                    int grain = BAYER4[bayerRow | (x & 3)];
                    if (zbuf[at] < near || inkMax < grain) continue;
                    float far = sqrtf((float)d2) * invR;
                    float heat = far * 2.4f + age * 3.4f + grain * 0.04f;
                    if (heat < 5.0f) color[at] = tn[(int)heat];
                }
            }
        }
        for (int o = 0; o < BITS * BIT_F; o += BIT_F) {
            float age = (time - bits[o+6]) / BIT_LIFE;
            if (age >= 1.0f || age < 0.0f || !project(cam, bits[o], bits[o+1], bits[o+2]) || eyeDistance(cam) < 8) continue;
            int size = cam.scale > 1.6f ? 2 : 1;
            int x0 = jsround(cam.sx), y0 = jsround(cam.sy);
            int16_t near = depth_pack(cam.depth - 2.0f);
            int kind = (int)bits[o+7];
            uint32_t tone = kind == 2 ? bitTones[2] : bitTones[((int)(time * 12.0f + o) & 1)];
            for (int y = y0; y < y0 + size; ++y) {
                for (int x = x0; x < x0 + size; ++x) {
                    if (x < 0 || y < 0 || x >= W || y >= H) continue;
                    int at = y * W + x;
                    if (zbuf[at] >= near && (age < 0.7f || (1.0f - age) * 50.0f > (float)BAYER4[((y & 3) << 2) | (x & 3)]))
                        color[at] = tone;
                }
            }
        }
    }
};
