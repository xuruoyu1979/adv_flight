// Ported from sprite-stack-kit examples/starter/src/terrain.js
#pragma once
#include "kit.h"
#include "camera.h"
#include "world.h"
#include <stdlib.h>

static constexpr float VIEW_DISTANCE = 1200;
static constexpr float FOG_START = 260;
static constexpr float FOG_BANDS = 8;
static constexpr float CLOUD_DRIFT_X = 6;
static constexpr float CLOUD_DRIFT_Y = 2.5f;

struct Caster {
    float x = 0, y = 0, z = 0;
    float cosv = 1, sinv = 0;
    float across = 1, along = 1;
    const uint8_t* footprint = nullptr;
    int width = 0, length = 0;
    int pivotK = 0;
};

static inline int terrainHash(int x, int y) {
    uint32_t h = ((uint32_t)x * 0x27d4eb2du) ^ ((uint32_t)y * 0x165667b1u);
    h = (h ^ (h >> 15)) * 0x85ebca6bu;
    h ^= h >> 13;
    return (int)(h & 255u);
}

static inline int flatRow(bool half, int q, int oddBelow, int h) {
    if (!half) return q - h;
    return q - (h >> 1) - (((h & 1) && oddBelow) ? 1 : 0);
}

template <bool HALF>
static __attribute__((noinline)) void flatDrawCloud(uint32_t* color, int16_t* zbuf, int W, int H, int maxY, int px,
        int qNow, int oddNow, int qPrev, int oddPrev, int thick, const uint32_t* cloudTop,
        const uint32_t* cloudUnder, const uint32_t* cloudSide, int16_t dq) {
    bool soft = thick == 1;
    if (maxY > H) maxY = H;
    int y0 = flatRow(HALF, qNow, oddNow, CLOUD_BASE + thick);
    int y1 = flatRow(HALF, qPrev, oddPrev, CLOUD_BASE + thick);
    if (y0 < 0) y0 = 0;
    if (y1 > maxY) y1 = maxY;
    if (y0 < y1) {
        uint32_t col = cloudTop[thick];
        for (int y = y0, o = y0 * W + px; y < y1; ++y, o += W) {
            if (color[o] != EMPTY || (soft && ((px + y) & 1) == 0)) continue;
            color[o] = col;
            zbuf[o] = dq;
        }
    }
    y0 = flatRow(HALF, qPrev, oddPrev, CLOUD_BASE);
    y1 = flatRow(HALF, qNow, oddNow, CLOUD_BASE);
    if (y0 < 0) y0 = 0;
    if (y1 > maxY) y1 = maxY;
    if (y0 < y1) {
        for (int y = y0, o = y0 * W + px; y < y1; ++y, o += W) {
            if (color[o] != EMPTY || (soft && ((px + y) & 1) == 0)) continue;
            color[o] = cloudUnder[0];
            zbuf[o] = dq;
        }
    }
    for (int layer = thick - 1; layer >= 0; --layer) {
        y0 = flatRow(HALF, qPrev, oddPrev, CLOUD_BASE + layer + 1);
        y1 = flatRow(HALF, qPrev, oddPrev, CLOUD_BASE + layer);
        if (y0 < 0) y0 = 0;
        if (y1 > maxY) y1 = maxY;
        if (y0 >= y1 || soft) continue;
        uint32_t col = cloudSide[layer];
        for (int y = y0, o = y0 * W + px; y < y1; ++y, o += W) {
            if (color[o] == EMPTY) { color[o] = col; zbuf[o] = dq; }
        }
    }
}

static inline bool flatAxisRange(float origin, float dir, float lo, float hi, float& rLo, float& rHi) {
    if (fabsf(dir) < 1e-6f) return origin >= lo && origin <= hi;
    float a = (lo - origin) / dir;
    float b = (hi - origin) / dir;
    if (a > b) { float t = a; a = b; b = t; }
    if (a > rLo) rLo = a;
    if (b < rHi) rHi = b;
    return rLo <= rHi;
}

template <int W, int H, bool HALF>
static __attribute__((noinline)) bool drawWorldFlat(Framebuffer& fb, const Camera& cam, const World& world,
        float time, const Caster* caster, float dStart, float dEnd) {
    uint32_t* color = fb.color.data();
    int16_t* zbuf = fb.depth.data();
    static int skyline[W];
    for (int i = 0; i < W; ++i) skyline[i] = H;

    float sinv = cam.sinv, cosv = cam.cosv, tilt = cam.tilt;
    float cx = cam.cx, cy = cam.cy, alt = cam.alt;
    const Palette& pal = world.palette;

    float baseX = cam.x - (float)fastFloor(cam.x / WORLD_SIZE) * WORLD_SIZE + WORLD_SIZE * 4.0f;
    float baseY = cam.y - (float)fastFloor(cam.y / WORLD_SIZE) * WORLD_SIZE + WORLD_SIZE * 4.0f;
    int surf = (int)(time * 30.0f);

    float casterX = 0, casterY = 0, reach = 0;
    int casterMinX = 0, casterSpanX = 0, casterMinY = 0, casterSpanY = 0;
    if (caster) {
        casterX = baseX + (caster->x - cam.x);
        casterY = baseY + (caster->y - cam.y);
        reach = caster->length * 0.8f / caster->along + 3.0f;
        float upMin = caster->z - (float)TOP_Z;
        float upMax = caster->z;
        int maxX = fastCeil(casterX + SUN_X * upMax + reach + 1.0f);
        int maxY = fastCeil(casterY + SUN_Y * upMax + reach + 1.0f);
        casterMinX = fastFloor(casterX + SUN_X * upMin - reach - 1.0f);
        casterMinY = fastFloor(casterY + SUN_Y * upMin - reach - 1.0f);
        casterSpanX = maxX - casterMinX;
        casterSpanY = maxY - casterMinY;
    }

    const float Z = HALF ? 0.5f : 1.0f;
    float d = dStart;
    float seaT = cy - Z * (tilt * d - alt) + 1e-5f;
    int rowBase = fastFloor(seaT);
    int oddNow = (HALF && (seaT - (float)rowBase) < 0.5f) ? 1 : 0;
    float climb = Z * tilt;
    float widest = 3.0f / Z;
    for (int guard = 0; d < dEnd && guard < 6000; ++guard) {
        float step = 1.0f / climb;
        if (step > widest) step = widest;
        if (step < 0.5f) step = 0.5f;
        d += step;
        seaT = cy - Z * (tilt * d - alt) + 1e-5f;
        int prevBase = rowBase;
        int oddPrev = oddNow;
        rowBase = fastFloor(seaT);
        oddNow = (HALF && (seaT - (float)rowBase) < 0.5f) ? 1 : 0;
        float stepX = cosv / Z;
        float stepY = sinv / Z;
        float wx = baseX + d * sinv - cx * stepX;
        float wy = baseY - d * cosv - cx * stepY;
        int casterPxLo = W, casterPxHi = -1;
        if (casterSpanX > 0 && casterSpanY > 0) {
            float rLo = 0.0f, rHi = (float)(W - 1);
            bool ok = flatAxisRange(wx, stepX, (float)(casterMinX - 1), (float)(casterMinX + casterSpanX + 1), rLo, rHi) &&
                      flatAxisRange(wy, stepY, (float)(casterMinY - 1), (float)(casterMinY + casterSpanY + 1), rLo, rHi);
            if (ok) {
                int lo = fastFloor(rLo);
                int hi = fastCeil(rHi);
                if (lo < 0) lo = 0;
                if (hi >= W) hi = W - 1;
                if (lo <= hi) { casterPxLo = lo; casterPxHi = hi; }
            }
        }

        int16_t dq = depth_pack(d);
        for (int px = 0; px < W; ++px, wx += stepX, wy += stepY) {
            int gx = (int)wx;
            int gy = (int)wy;

            uint16_t cv = cellAt(world, gx, gy);
            int edge = skyline[px];
            int thick = (cv >> 11) & 7;
            if (thick != 0)
                flatDrawCloud<HALF>(color, zbuf, W, H, edge, px, rowBase, oddNow, prevBase, oddPrev, thick,
                              pal.cloudTop, &pal.cloudUnder, pal.cloudSide, dq);

            int h = cv & 63;
            int top = flatRow(HALF, rowBase, oddNow, h);
            int wall = flatRow(HALF, prevBase, oddPrev, h);
            if (top >= edge && wall >= edge) continue;
            int mat = (cv >> 6) & 31;

            bool shaded = (cv & 0x4000) != 0;
            if (!shaded && (unsigned)(px - casterPxLo) <= (unsigned)(casterPxHi - casterPxLo) &&
                     (unsigned)(gx - casterMinX) < (unsigned)casterSpanX &&
                     (unsigned)(gy - casterMinY) < (unsigned)casterSpanY) {
                float up = caster->z - h;
                float qx = (float)gx - casterX - SUN_X * up;
                float qy = (float)gy - casterY - SUN_Y * up;
                if (qx > -reach && qx < reach && qy > -reach && qy < reach) {
                    int i = fastFloor((qx * caster->cosv + qy * caster->sinv) * caster->across + caster->width / 2.0f);
                    int kk = fastFloor(caster->pivotK - (qx * caster->sinv - qy * caster->cosv) * caster->along + 0.5f);
                    if (i >= 0 && kk >= 0 && i < caster->width && kk < caster->length &&
                        caster->footprint[kk * caster->width + i] == 1) shaded = true;
                }
            }

            uint32_t topCol = shaded ? pal.topShade[mat] : pal.topLit[mat];
            if (mat < WATER_BELOW) {
                if (mat == MAT_SURF) {
                    if (((terrainHash(gx, gy) + surf) & 255) < 110)
                        topCol = shaded ? pal.topShade[MAT_SHALLOW] : pal.foam;
                }
            }

            if (wall < edge) {
                uint32_t sideCol = mat < WATER_BELOW ? topCol
                    : (shaded ? pal.sideShade[mat] : pal.sideLit[mat]);
                if (wall < 0) wall = 0;
                if (edge - wall == 1) {
                    int o = wall * W + px;
                    if (color[o] == EMPTY) { color[o] = sideCol; zbuf[o] = dq; }
                } else if (edge - wall > 1) {
                    for (int y = wall, o = wall * W + px; y < edge; ++y, o += W) {
                        if (color[o] == EMPTY) { color[o] = sideCol; zbuf[o] = dq; }
                    }
                }
                edge = wall;
            }
            if (top < edge) {
                int y0 = top < 0 ? 0 : top;
                if (edge - y0 == 1) {
                    int o = y0 * W + px;
                    if (color[o] == EMPTY) { color[o] = topCol; zbuf[o] = dq; }
                } else if (edge - y0 > 1) {
                    for (int y = y0, o = y0 * W + px; y < edge; ++y, o += W) {
                        if (color[o] == EMPTY) { color[o] = topCol; zbuf[o] = dq; }
                    }
                }
                edge = top;
            }
            skyline[px] = edge;
        }
    }
    bool allFilled = true;
    for (int x = 0; x < W; ++x) {
        if (skyline[x] > 0) { allFilled = false; break; }
    }
    return allFilled;
}

// Active level mip map lives in internal RAM (131,072 bytes) as a flat
// 256x256 uint16 table for single-index lookups in the hot loop.
static uint16_t* wfMipRam = nullptr;
static const uint16_t* wfMipCells = nullptr;
static const World* wfMipLoaded = nullptr;
static constexpr size_t WF_MIP_RAM_BYTES = WF_MIPCELLS_BYTES;

// Reserve the mip RAM early at startup, before the heap gets fragmented.
static inline void wfReserveMip() {
    if (!wfMipRam) wfMipRam = (uint16_t*)malloc(WF_MIP_RAM_BYTES);
}

static void prepareMip(const World& world) {
    if (wfMipLoaded == &world) return;
    wfReserveMip();
    if (wfMipRam) {
        memcpy(wfMipRam, world.mipCells, WF_MIPCELLS_BYTES);
        wfMipCells = wfMipRam;
    } else {
        wfMipCells = world.mipCells; // fallback: read mapped flash directly
    }
    wfMipLoaded = &world;
}

static inline uint16_t cellMipAt(const World& w, int x, int y) {
    (void)w;
    uint32_t ux = ((uint32_t)x & WORLD_MASK) >> 2;
    uint32_t uy = ((uint32_t)y & WORLD_MASK) >> 2;
    return wfMipCells[(uy << 8) | ux];
}

// Fogged palettes depend only on the level palette; build them once per level
// (and before splitting the render across cores, so they are read-only then).
static uint32_t fogTopLit[9][MAT_COUNT];
static uint32_t fogTopShade[9][MAT_COUNT];
static uint32_t fogSideLit[9][MAT_COUNT];
static uint32_t fogSideShade[9][MAT_COUNT];
static uint32_t fogFoam[9], fogShallowShade[9];
static uint32_t fogCloudTop[9][CLOUD_LAYERS + 1];
static uint32_t fogCloudUnder[9];
static const Palette* fogPreparedFor = nullptr;

static void prepareFog(const Palette& pal) {
    if (fogPreparedFor == &pal) return;
    fogPreparedFor = &pal;
    for (int fi = 0; fi < 9; ++fi) {
        int amt = fi * 32;
        for (int mm = 0; mm < MAT_COUNT; ++mm) {
            fogTopLit[fi][mm] = amt ? mixColor(pal.topLit[mm], pal.haze, amt) : pal.topLit[mm];
            fogTopShade[fi][mm] = amt ? mixColor(pal.topShade[mm], pal.haze, amt) : pal.topShade[mm];
            fogSideLit[fi][mm] = amt ? mixColor(pal.sideLit[mm], pal.haze, amt) : pal.sideLit[mm];
            fogSideShade[fi][mm] = amt ? mixColor(pal.sideShade[mm], pal.haze, amt) : pal.sideShade[mm];
        }
        fogFoam[fi] = amt ? mixColor(pal.foam, pal.haze, amt) : pal.foam;
        fogShallowShade[fi] = amt ? mixColor(pal.topShade[MAT_SHALLOW], pal.haze, amt) : pal.topShade[MAT_SHALLOW];
        for (int cl = 0; cl <= CLOUD_LAYERS; ++cl)
            fogCloudTop[fi][cl] = amt ? mixColor(pal.cloudTop[cl], pal.haze, amt) : pal.cloudTop[cl];
        fogCloudUnder[fi] = amt ? mixColor(pal.cloudUnder, pal.haze, amt) : pal.cloudUnder;
    }
}

template <int W, int H>
static bool drawWorldPersp(Framebuffer& fb, const Camera& cam, const World& world, float time, const Caster* caster,
                           float d, float dEnd, float viewDistance, float fogStart) {
    uint32_t* color = fb.color.data();
    int16_t* zbuf = fb.depth.data();
    float sinv = cam.sinv, cosv = cam.cosv, persp = cam.persp, tilt = cam.tilt, zoom = cam.zoom;
    float cx = cam.cx, cy = cam.cy, alt = cam.alt;
    // General perspective path (chase / cockpit / view transitions).
    static int skyline[W];
    for (int i = 0; i < W; ++i) skyline[i] = H;
    static int rowsBufA[TOP_Z + 2];
    static int rowsBufB[TOP_Z + 2];

    float baseX = cam.x - (float)fastFloor(cam.x / WORLD_SIZE) * WORLD_SIZE + WORLD_SIZE * 4.0f;
    float baseY = cam.y - (float)fastFloor(cam.y / WORLD_SIZE) * WORLD_SIZE + WORLD_SIZE * 4.0f;
    int surf = (int)(time * 30.0f);

    float casterX = 0, casterY = 0, reach = 0;
    int casterMinX = 0, casterSpanX = 0, casterMinY = 0, casterSpanY = 0;
    float casterUGx = 0, casterUGy = 0, casterVGx = 0, casterVGy = 0;
    float casterUAtH[TOP_Z + 1];
    float casterVAtH[TOP_Z + 1];
    if (caster) {
        casterX = baseX + (caster->x - cam.x);
        casterY = baseY + (caster->y - cam.y);
        reach = caster->length * 0.8f / caster->along + 3.0f;
        float upMin = caster->z - (float)TOP_Z;
        float upMax = caster->z;
        int maxX = fastCeil(casterX + SUN_X * upMax + reach + 1.0f);
        int maxY = fastCeil(casterY + SUN_Y * upMax + reach + 1.0f);
        casterMinX = fastFloor(casterX + SUN_X * upMin - reach - 1.0f);
        casterMinY = fastFloor(casterY + SUN_Y * upMin - reach - 1.0f);
        casterSpanX = maxX - casterMinX;
        casterSpanY = maxY - casterMinY;
        float cCos = caster->cosv, cSin = caster->sinv;
        float cAcross = caster->across, cAlong = caster->along;
        float A = -casterX - SUN_X * caster->z;
        float B = -casterY - SUN_Y * caster->z;
        casterUGx = cCos * cAcross;
        casterUGy = cSin * cAcross;
        casterVGx = -cSin * cAlong;
        casterVGy = cCos * cAlong;
        float uH = (SUN_X * cCos + SUN_Y * cSin) * cAcross;
        float uC = (A * cCos + B * cSin) * cAcross + caster->width / 2.0f;
        float vH = -(SUN_X * cSin - SUN_Y * cCos) * cAlong;
        float vC = caster->pivotK - (A * cSin - B * cCos) * cAlong + 0.5f;
        for (int hh = 0; hh <= TOP_Z; ++hh) {
            casterUAtH[hh] = uC + uH * (float)hh;
            casterVAtH[hh] = vC + vH * (float)hh;
        }
    }

    float den = 1.0f + persp * d;
    float k = zoom / den;
    float sea = cy - k * (tilt * d - alt) + 1e-5f;
    int* rowsNow = rowsBufA;
    int* rowsPrev = rowsBufB;
    for (int z = 0; z <= TOP_Z; ++z) rowsNow[z] = fastFloor(sea - k * (float)z);
    float climb = zoom * (tilt + persp * alt);
    float inv_climb = wf_recip(climb);
    float inv_zoom = wf_recip(zoom);
    int active = W;

    for (int guard = 0; d < dEnd && guard < 6000 && active > 0; ++guard) {
        float step = (den * den) * inv_climb;
        float widest = (3.0f * den) * inv_zoom;
        if (step > widest) step = widest;
        if (step < 0.5f) step = 0.5f;
        d += step;
        den = 1.0f + persp * d;
        k = zoom * wf_recip(den);
        sea = cy - k * (tilt * d - alt) + 1e-5f;
        int* newRows = rowsPrev;
        for (int z = 0; z <= TOP_Z; ++z) newRows[z] = fastFloor(sea - k * (float)z);
        rowsPrev = rowsNow;
        rowsNow = newRows;

        int16_t dq = depth_pack(d);
        float stepX = cosv * den * inv_zoom;
        float stepY = sinv * den * inv_zoom;
        bool useMip = (fabsf(stepX) > 0.5f || fabsf(stepY) > 0.5f);
        float wx = baseX + d * sinv - cx * stepX;
        float wy = baseY - d * cosv - cx * stepY;

        int fogIdx = 0;
        if (persp > 0.0f && d > fogStart) {
            float f = fminf(1.0f, (d - fogStart) * wf_recip(viewDistance - fogStart));
            fogIdx = imin(8, jsround(sqrtf(f) * FOG_BANDS));
        }

        int casterPxLo = W, casterPxHi = -1;
        if (casterSpanX > 0 && casterSpanY > 0) {
            float rLo = 0.0f, rHi = (float)(W - 1);
            bool ok = flatAxisRange(wx, stepX, (float)(casterMinX - 1), (float)(casterMinX + casterSpanX + 1), rLo, rHi) &&
                      flatAxisRange(wy, stepY, (float)(casterMinY - 1), (float)(casterMinY + casterSpanY + 1), rLo, rHi);
            if (ok) {
                int lo = fastFloor(rLo);
                int hi = fastCeil(rHi);
                if (lo < 0) lo = 0;
                if (hi >= W) hi = W - 1;
                if (lo <= hi) { casterPxLo = lo; casterPxHi = hi; }
            }
        }

        for (int px = 0; px < W; ++px, wx += stepX, wy += stepY) {
            int gx = (int)wx;
            int gy = (int)wy;

            uint16_t cv = useMip ? cellMipAt(world, gx, gy) : cellAt(world, gx, gy);
            int edge = skyline[px];
            int thick = (cv >> 11) & 7;
            if (thick != 0) {
                bool soft = thick == 1;
                int y0 = rowsNow[CLOUD_BASE + thick];
                int y1 = rowsPrev[CLOUD_BASE + thick];
                if (y0 < 0) y0 = 0;
                if (y1 > edge) y1 = edge;
                if (y0 < y1) {
                    uint32_t col = fogCloudTop[fogIdx][thick];
                    for (int y = y0, o = y0 * W + px; y < y1; ++y, o += W) {
                        if (color[o] != EMPTY || (soft && ((px + y) & 1) == 0)) continue;
                        color[o] = col;
                        zbuf[o] = dq;
                    }
                }
                y0 = rowsPrev[CLOUD_BASE];
                y1 = rowsNow[CLOUD_BASE];
                if (y0 < 0) y0 = 0;
                if (y1 > edge) y1 = edge;
                if (y0 < y1) {
                    uint32_t col = fogCloudUnder[fogIdx];
                    for (int y = y0, o = y0 * W + px; y < y1; ++y, o += W) {
                        if (color[o] != EMPTY || (soft && ((px + y) & 1) == 0)) continue;
                        color[o] = col;
                        zbuf[o] = dq;
                    }
                }

            }

            int h = cv & 63;
            int top = rowsNow[h];
            int wall = rowsPrev[h];
            if (top >= edge && wall >= edge) continue;
            int mat = (cv >> 6) & 31;

            bool shaded = (cv & 0x4000) != 0;
            if (!shaded && (unsigned)(px - casterPxLo) <= (unsigned)(casterPxHi - casterPxLo) &&
                (unsigned)(gx - casterMinX) < (unsigned)casterSpanX &&
                (unsigned)(gy - casterMinY) < (unsigned)casterSpanY) {
                int i = fastFloor((float)gx * casterUGx + (float)gy * casterUGy + casterUAtH[h]);
                int kk = fastFloor((float)gx * casterVGx + (float)gy * casterVGy + casterVAtH[h]);
                if (i >= 0 && kk >= 0 && i < caster->width && kk < caster->length &&
                    caster->footprint[kk * caster->width + i] == 1) shaded = true;
            }

            uint32_t topCol = shaded ? fogTopShade[fogIdx][mat] : fogTopLit[fogIdx][mat];
            if (mat < WATER_BELOW) {
                if (mat == MAT_SURF) {
                    if (((terrainHash(gx, gy) + surf) & 255) < 110)
                        topCol = shaded ? fogShallowShade[fogIdx] : fogFoam[fogIdx];
                }
            }

            if (wall < edge) {
                uint32_t sideCol = mat < WATER_BELOW ? topCol
                    : (shaded ? fogSideShade[fogIdx][mat] : fogSideLit[fogIdx][mat]);
                if (wall < 0) wall = 0;
                if (edge - wall == 1) {
                    int o = wall * W + px;
                    if (color[o] == EMPTY) { color[o] = sideCol; zbuf[o] = dq; }
                } else {
                    for (int y = wall, o = wall * W + px; y < edge; ++y, o += W) {
                        if (color[o] == EMPTY) { color[o] = sideCol; zbuf[o] = dq; }
                    }
                }
                edge = wall;
            }
            if (top < edge) {
                int y0 = top < 0 ? 0 : top;
                if (edge - y0 == 1) {
                    int o = y0 * W + px;
                    if (color[o] == EMPTY) { color[o] = topCol; zbuf[o] = dq; }
                } else {
                    for (int y = y0, o = y0 * W + px; y < edge; ++y, o += W) {
                        if (color[o] == EMPTY) { color[o] = topCol; zbuf[o] = dq; }
                    }
                }
                edge = top;
            }
            if (skyline[px] > 0 && edge <= 0) --active;
            skyline[px] = edge;
        }
    }
    return false;
}


static bool drawWorld(Framebuffer& fb, const Camera& cam, const World& world, float time, const Caster* caster) {
    prepareFog(world.palette);
    prepareMip(world);
    int W = fb.width, H = fb.height;
    float persp = cam.persp, tilt = cam.tilt, zoom = cam.zoom;
    float cy = cam.cy, alt = cam.alt;

    float below = H - cy;
    float nearest = persp > 0.0f ? -0.8f / persp : -1e9f;
    float eye = persp > 0.0f ? alt + tilt / persp : 1e9f;
    float spread = zoom * tilt + persp * below;
    float d = nearest;
    if (eye > TOP_Z + 1 && spread > 1e-6f) d = fmaxf(nearest, (zoom * (alt - TOP_Z) - below) / spread - 2.0f);
    float viewDistance = VIEW_DISTANCE + 4.0f * alt;
    float fogStart = FOG_START + 2.5f * alt;
    float above = cy + 2.0f;
    float dEnd = viewDistance;
    if (zoom * tilt > persp * above) dEnd = fminf(viewDistance, (zoom * alt + above) / (zoom * tilt - persp * above));

    if (persp == 0.0f && zoom == 1.0f && W == 400 && H == 240) {
        return drawWorldFlat<400, 240, false>(fb, cam, world, time, caster, d, dEnd);
    }
    if (persp == 0.0f && zoom == 0.5f && W == 200 && H == 120) {
        return drawWorldFlat<200, 120, true>(fb, cam, world, time, caster, d, dEnd);
    }

    if (W == 120 && H == 68) {
        return drawWorldPersp<120, 68>(fb, cam, world, time, caster, d, dEnd, viewDistance, fogStart);
    }
    if (W == 200 && H == 120) {
        return drawWorldPersp<200, 120>(fb, cam, world, time, caster, d, dEnd, viewDistance, fogStart);
    }
    if (W == 400 && H == 240) {
        return drawWorldPersp<400, 240>(fb, cam, world, time, caster, d, dEnd, viewDistance, fogStart);
    }
    return false;
}


static void drawSky(Framebuffer& fb, const Camera& cam, const World& world, float span) {
    int W = fb.width, H = fb.height;
    uint32_t* color = fb.color.data();
    const Palette& pal = world.palette;
    int horizon = imin(H, fastFloor(horizonRow(cam)));
    const int bands = 8;
    float invSpan = wf_recip(span);
    for (int y = 0; y < H; ++y) {
        int o = y * W;
        if (y >= horizon) {
            uint32_t col = pal.haze;
            for (int x = 0; x < W; ++x, ++o)
                if (color[o] == EMPTY) color[o] = col;
            continue;
        }
        float t = ((float)(horizon - y) * invSpan) * (float)(bands - 1);
        int band = fastFloor(t);
        float edge = (t - band - 0.65f) * 3.0f;
        int b0 = band;
        if (b0 < 0) b0 = 0;
        if (b0 >= bands) b0 = bands - 1;
        if (edge <= 0.0f) {
            uint32_t col = pal.sky[b0];
            for (int x = 0; x < W; ++x, ++o)
                if (color[o] == EMPTY) color[o] = col;
        } else if (edge >= 1.0f) {
            int b1 = b0 + 1;
            if (b1 >= bands) b1 = bands - 1;
            uint32_t col = pal.sky[b1];
            for (int x = 0; x < W; ++x, ++o)
                if (color[o] == EMPTY) color[o] = col;
        } else {
            int b1 = b0 + 1;
            if (b1 >= bands) b1 = bands - 1;
            uint32_t c0 = pal.sky[b0], c1 = pal.sky[b1];
            float thresh = edge * 16.0f;
            const int* bayer = &BAYER4[(y & 3) << 2];
            uint32_t cols[4];
            for (int k = 0; k < 4; ++k) cols[k] = (thresh > (float)bayer[k]) ? c1 : c0;
            for (int x = 0; x < W; ++x, ++o)
                if (color[o] == EMPTY) color[o] = cols[x & 3];
        }
    }
}
