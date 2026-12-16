// Included twice with different SFX to give each render core its own state.
#define CAT_(a, b) a##b
#define CAT(a, b) CAT_(a, b)
static int CAT(rowsNow_, SFX)[TOP_Z + 2];
static int CAT(rowsPrev_, SFX)[TOP_Z + 2];
static int CAT(skyline_, SFX)[SHEET_MAX_SIDE + 18];
static uint32_t CAT(fTopLit_, SFX)[MAT_COUNT], CAT(fTopShade_, SFX)[MAT_COUNT],
    CAT(fSideLit_, SFX)[MAT_COUNT], CAT(fSideShade_, SFX)[MAT_COUNT];
static uint32_t CAT(fFoam_, SFX), CAT(fGlint_, SFX), CAT(fCloudUnder_, SFX);
static uint32_t CAT(fCloudTop_, SFX)[CLOUD_LAYERS + 1], CAT(fCloudSide_, SFX)[CLOUD_LAYERS + 1];
static int CAT(fogLevel_, SFX);
static int CAT(castMinGx_, SFX)[TOP_Z + 2], CAT(castMaxGx_, SFX)[TOP_Z + 2],
    CAT(castMinGy_, SFX)[TOP_Z + 2], CAT(castMaxGy_, SFX)[TOP_Z + 2];

#define rowsNow CAT(rowsNow_, SFX)
#define rowsPrev CAT(rowsPrev_, SFX)
#define skyline CAT(skyline_, SFX)
#define fTopLit CAT(fTopLit_, SFX)
#define fTopShade CAT(fTopShade_, SFX)
#define fSideLit CAT(fSideLit_, SFX)
#define fSideShade CAT(fSideShade_, SFX)
#define fFoam CAT(fFoam_, SFX)
#define fGlint CAT(fGlint_, SFX)
#define fCloudUnder CAT(fCloudUnder_, SFX)
#define fCloudTop CAT(fCloudTop_, SFX)
#define fCloudSide CAT(fCloudSide_, SFX)
#define fogLevel CAT(fogLevel_, SFX)
#define castMinGx CAT(castMinGx_, SFX)
#define castMaxGx CAT(castMaxGx_, SFX)
#define castMinGy CAT(castMinGy_, SFX)
#define castMaxGy CAT(castMaxGy_, SFX)

static void DRAW_FN(Fb* fb, const Cam* cam, const World* world, float time,
                             const Caster* caster, int px0, int px1) {
    int W = fb->width, H = fb->height;
    uint32_t* color = fb->color;
    int16_t* zbuf = fb->depth;
    fogLevel = -1;

    for(int i = 0; i < W && i < (int)(sizeof(skyline) / sizeof(skyline[0])); i++) skyline[i] = H;

    float sn = cam->sin_, cs = cam->cos_, persp = cam->persp, tilt = cam->tilt, zoom = cam->zoom,
          cx = cam->cx, cy = cam->cy, alt = cam->alt;
    const Palette* pal = &world->palette;

    float baseX = cam->x - floorf(cam->x / WORLD_SIZE) * WORLD_SIZE + WORLD_SIZE * 4;
    float baseY = cam->y - floorf(cam->y / WORLD_SIZE) * WORLD_SIZE + WORLD_SIZE * 4;
    float driftX = fmodf(time * CLOUD_DRIFT_X, (float)CLOUD_SIZE);
    float driftY = fmodf(time * CLOUD_DRIFT_Y, (float)CLOUD_SIZE);
    float cloudX = CLOUD_SIZE * 16 - driftX;
    float cloudY = CLOUD_SIZE * 16 - driftY;
    int cloudXi = (int)cloudX;
    int cloudYi = (int)cloudY;
    int shadowDx[TOP_Z + 2], shadowDy[TOP_Z + 2];
    for(int z = 0; z <= TOP_Z; z++) {
        float lift = CLOUD_BASE - z;
        shadowDx[z] = ifloor(-SUN_X * lift + cloudX);
        shadowDy[z] = ifloor(-SUN_Y * lift + cloudY);
    }
    int twinkle = (int)(time * 40.0f);
    int surf = (int)(time * 30.0f);

    fogLevel = -1;
    float casterX = 0, casterY = 0, reach = 0;
    if(caster) {
        casterX = baseX + (caster->x - cam->x);
        casterY = baseY + (caster->y - cam->y);
        reach = caster->length * 0.8f / caster->along + 3;
        // Per-height integer bounding boxes of the rotated footprint, so most
        // ground cells can reject shadow lookups with a couple of compares.
        float cc = caster->cos_, ss = caster->sin_;
        float invAcross = fast_recip(caster->across);
        float invAlong = fast_recip(caster->along);
        float uMin = -caster->width * 0.5f * invAcross;
        float uMax = caster->width * 0.5f * invAcross;
        float vMin = (caster->pivotK - caster->length + 0.5f) * invAlong;
        float vMax = (caster->pivotK + 0.5f) * invAlong;
        float x0 = uMin * cc + vMin * ss, x1 = uMin * cc + vMax * ss;
        float x2 = uMax * cc + vMin * ss, x3 = uMax * cc + vMax * ss;
        float y0 = uMin * ss - vMin * cc, y1 = uMin * ss - vMax * cc;
        float y2 = uMax * ss - vMin * cc, y3 = uMax * ss - vMax * cc;
        float qxMin = fminf(fminf(x0, x1), fminf(x2, x3)) - 1.0f;
        float qxMax = fmaxf(fmaxf(x0, x1), fmaxf(x2, x3)) + 1.0f;
        float qyMin = fminf(fminf(y0, y1), fminf(y2, y3)) - 1.0f;
        float qyMax = fmaxf(fmaxf(y0, y1), fmaxf(y2, y3)) + 1.0f;
        for(int h = 0; h <= TOP_Z; h++) {
            float up = caster->z - h;
            float ax = casterX + SUN_X * up;
            float ay = casterY + SUN_Y * up;
            castMinGx[h] = js_floor(ax + qxMin) - 1;
            castMaxGx[h] = js_ceil(ax + qxMax) + 1;
            castMinGy[h] = js_floor(ay + qyMin) - 1;
            castMaxGy[h] = js_ceil(ay + qyMax) + 1;
        }
    }

    float below = H - cy;
    float nearest = persp > 0 ? -0.8f / persp : -1e9f;
    float eye = persp > 0 ? alt + tilt / persp : 1e9f;
    float spread = zoom * tilt + persp * below;
    float d = nearest;
    if(eye > TOP_Z + 1 && spread > 1e-6f)
        d = fmaxf(nearest, (zoom * (alt - TOP_Z) - below) / spread - 2);
    float viewDistance = VIEW_DISTANCE + 4 * alt;
    float fogStart = FOG_START + 2.5f * alt;
    float above = cy + 2;
    float dEnd = viewDistance;
    if(zoom * tilt > persp * above)
        dEnd = fminf(viewDistance, (zoom * alt + above) / (zoom * tilt - persp * above));

    float den = 1 + persp * d;
    float k = zoom * fast_recip(den);
    float sea = cy - k * (tilt * d - alt) + 1e-5f;
    if(k == 1.0f) {
        int base = ifloor(sea);
        for(int z = 0; z <= TOP_Z; z++) rowsNow[z] = base - z;
    } else {
        for(int z = 0; z <= TOP_Z; z++) rowsNow[z] = ifloor(sea - k * z);
    }
    float climb = zoom * (tilt + persp * alt);
    float inv_climb = fast_recip(climb);
    float inv_zoom = fast_recip(zoom);

    float invFogSpan = fast_recip(viewDistance - fogStart);
    for(int guard = 0; d < dEnd && guard < 6000; guard++) {
        float step = (den * den) * inv_climb;
        float widest = (3 * den) * inv_zoom;
        if(step > widest) step = widest;
        if(step < 0.5f) step = 0.5f;
        d += step;
        den = 1 + persp * d;
        k = zoom * fast_recip(den);
        sea = cy - k * (tilt * d - alt) + 1e-5f;
        if(k == 1.0f) {
            int base = ifloor(sea);
            for(int z = 0; z <= TOP_Z; z++) {
                rowsPrev[z] = rowsNow[z];
                rowsNow[z] = base - z;
            }
        } else {
            for(int z = 0; z <= TOP_Z; z++) {
                rowsPrev[z] = rowsNow[z];
                rowsNow[z] = ifloor(sea - k * z);
            }
        }
        float stepX = cs * den * inv_zoom;
        float stepY = sn * den * inv_zoom;
        int16_t dq = depth_pack(d);
        bool farStep = (fabsf(stepX) > 1.5f || fabsf(stepY) > 1.5f);
        bool useMip4 = farStep && mipValid && !terrainBanked;
        bool useMip8 = farStep && !useMip4;
        float startX = baseX + d * sn - cx * stepX;
        float startY = baseY - d * cs - cx * stepY;
        int32_t stepXi = (int32_t)(stepX * 65536.0f);
        int32_t stepYi = (int32_t)(stepY * 65536.0f);
        int32_t startXi = (int32_t)(startX * 65536.0f) + px0 * stepXi;
        int32_t startYi = (int32_t)(startY * 65536.0f) + px0 * stepYi;
        int32_t wxi, wyi;

        int fog = 0;
        if(persp > 0 && d > fogStart) {
            float f = (d - fogStart) * invFogSpan;
            if(f > 1) f = 1;
            // round(sqrt(f) * 8) by comparing against squared half-step thresholds
            int lvl = 0;
            lvl += f >= 0.00390625f;
            lvl += f >= 0.03515625f;
            lvl += f >= 0.09765625f;
            lvl += f >= 0.19140625f;
            lvl += f >= 0.31640625f;
            lvl += f >= 0.47265625f;
            lvl += f >= 0.66015625f;
            lvl += f >= 0.87890625f;
            fog = lvl * 32;
        }
        if(fog != fogLevel) {
            fogLevel = fog;
            uint32_t haze = pal->haze;
            for(int m = 0; m < MAT_COUNT; m++) {
                fTopLit[m] = fog ? mix_color(pal->topLit[m], haze, fog) : pal->topLit[m];
                fTopShade[m] = fog ? mix_color(pal->topShade[m], haze, fog) : pal->topShade[m];
                fSideLit[m] = fog ? mix_color(pal->sideLit[m], haze, fog) : pal->sideLit[m];
                fSideShade[m] = fog ? mix_color(pal->sideShade[m], haze, fog) : pal->sideShade[m];
            }
            fFoam = fog ? mix_color(pal->foam, haze, fog) : pal->foam;
            fGlint = fog ? mix_color(pal->glint, haze, fog) : pal->glint;
            fCloudUnder = fog ? mix_color(pal->cloudUnder, haze, fog) : pal->cloudUnder;
            for(int k2 = 0; k2 <= CLOUD_LAYERS; k2++) {
                fCloudTop[k2] = fog ? mix_color(pal->cloudTop[k2], haze, fog) : pal->cloudTop[k2];
                fCloudSide[k2] = fog ? mix_color(pal->cloudSide[k2], haze, fog) : pal->cloudSide[k2];
            }
        }
        bool crisp = k > 0.55f;

        // ── clouds ────────────────────────────────────────────────
        int cloudMaxY = rowsNow[CLOUD_BASE] > rowsPrev[CLOUD_BASE] ? rowsNow[CLOUD_BASE]
                                                                   : rowsPrev[CLOUD_BASE];
        int cloudMinY = rowsNow[TOP_Z] < rowsPrev[TOP_Z] ? rowsNow[TOP_Z] : rowsPrev[TOP_Z];
        if(cloudMaxY > 0 && cloudMinY < H) {
            int cTop0[CLOUD_LAYERS + 1], cTop1[CLOUD_LAYERS + 1];
            for(int t = 1; t <= CLOUD_LAYERS; t++) {
                int y0 = rowsNow[CLOUD_BASE + t], y1 = rowsPrev[CLOUD_BASE + t];
                cTop0[t] = y0 < 0 ? 0 : y0;
                cTop1[t] = y1 > H ? H : y1;
            }
            int u0 = rowsPrev[CLOUD_BASE], u1 = rowsNow[CLOUD_BASE];
            u0 = u0 < 0 ? 0 : u0;
            u1 = u1 > H ? H : u1;
            int cSide0[CLOUD_LAYERS], cSide1[CLOUD_LAYERS];
            for(int layer = 0; layer < CLOUD_LAYERS; layer++) {
                int y0 = rowsPrev[CLOUD_BASE + layer + 1];
                int y1 = rowsPrev[CLOUD_BASE + layer];
                cSide0[layer] = y0 < 0 ? 0 : y0;
                cSide1[layer] = y1 > H ? H : y1;
            }
            wxi = startXi;
            wyi = startYi;
            int cloudGx = 0x7fffffff, cloudGy = 0x7fffffff;
            uint8_t cacheThick = 0;
            for(int px = px0; px < px1; px++, wxi += stepXi, wyi += stepYi) {
                int gx = wxi >> 16;
                int gy = wyi >> 16;
                uint8_t thick;
                if(gx == cloudGx && gy == cloudGy) {
                    thick = cacheThick;
                } else {
                    int clx = gx + cloudXi, cly = gy + cloudYi;
                    thick = world_cloud_any(world, clx, cly) ? world_cloud(world, clx, cly) : 0;
                    cloudGx = gx;
                    cloudGy = gy;
                    cacheThick = thick;
                }
                if(thick == 0) continue;
                bool soft = thick == 1;
                int y0 = cTop0[thick], y1 = cTop1[thick];
                if(y0 < y1) {
                    uint32_t col = fCloudTop[thick];
                    for(int y = y0, o = y0 * W + px; y < y1; y++, o += W) {
                        if(color[o] != EMPTY_COLOR || (soft && ((px + y) & 1) == 0)) continue;
                        color[o] = col;
                        zbuf[o] = dq;
                    }
                }
                if(u0 < u1) {
                    uint32_t col = fCloudUnder;
                    for(int y = u0, o = u0 * W + px; y < u1; y++, o += W) {
                        if(color[o] != EMPTY_COLOR || (soft && ((px + y) & 1) == 0)) continue;
                        color[o] = col;
                        zbuf[o] = dq;
                    }
                }
                for(int layer = thick - 1; layer >= 0; layer--) {
                    y0 = cSide0[layer];
                    y1 = cSide1[layer];
                    if(y0 >= y1 || soft) continue;
                    uint32_t col = fCloudSide[layer];
                    for(int y = y0, o = y0 * W + px; y < y1; y++, o += W) {
                        if(color[o] == EMPTY_COLOR) {
                            color[o] = col;
                            zbuf[o] = dq;
                        }
                    }
                }
            }
        }

        // ── ground ────────────────────────────────────────────────
        if(rowsNow[GROUND_MAX] >= H && rowsPrev[GROUND_MAX] >= H) continue;
        int maxTop = rowsNow[GROUND_MAX], maxWall = rowsPrev[GROUND_MAX];
        wxi = startXi;
        wyi = startYi;
        int cellGx = 0x7fffffff, cellGy = 0x7fffffff;
        int cellH = 0, cellMat = -1;
        uint32_t cellIdx = 0;
        bool cellMip = false;
        int shadeGx = 0x7fffffff, shadeGy = 0x7fffffff;
        uint32_t cacheTop = 0, cacheSide = 0;
        for(int px = px0; px < px1; px++, wxi += stepXi, wyi += stepYi) {
            int gx = wxi >> 16;
            int gy = wyi >> 16;
            int edge = skyline[px];
            if(maxTop >= edge && maxWall >= edge) continue;
            uint8_t h;
            uint8_t mat;
            uint32_t idx;
            bool isMip;
            if(gx == cellGx && gy == cellGy) {
                h = (uint8_t)cellH;
                mat = (uint8_t)cellMat;
                idx = cellIdx;
                isMip = cellMip;
            } else {
                uint32_t ux = (uint32_t)gx & WORLD_MASK;
                uint32_t uy = (uint32_t)gy & WORLD_MASK;
                uint16_t cv;
                if(useMip4) {
                    cv = mip_cell(world, ux, uy);
                    isMip = true;
                } else if(useMip8) {
                    cv = mip8_cell(world, ux, uy);
                    isMip = true;
                } else {
                    cv = world_cell(world, gx, gy);
                    isMip = false;
                }
                h = (uint8_t)(cv & 255);
                mat = (uint8_t)(cv >> 8);
                idx = 0;
                cellGx = gx;
                cellGy = gy;
                cellH = h;
                cellMat = (int)mat;
                cellIdx = idx;
                cellMip = isMip;
                shadeGx = 0x7fffffff;
            }
            int top = rowsNow[h];
            int wall = rowsPrev[h];
            if(top >= edge && wall >= edge) continue;
            uint32_t topCol, sideCol;
            if(gx == shadeGx && gy == shadeGy) {
                topCol = cacheTop;
                sideCol = cacheSide;
            } else {
                bool shaded = false;
                int overx = gx + shadowDx[h];
                int overy = gy + shadowDy[h];
                if(world_cloud_any(world, overx, overy))
                    shaded = true;
                else if(caster && gx >= castMinGx[h] && gx <= castMaxGx[h] &&
                        gy >= castMinGy[h] && gy <= castMaxGy[h]) {
                    float up = caster->z - h;
                    float qx = gx - casterX - SUN_X * up;
                    float qy = gy - casterY - SUN_Y * up;
                    if(qx > -reach && qx < reach && qy > -reach && qy < reach) {
                        int i = ifloor((qx * caster->cos_ + qy * caster->sin_) * caster->across +
                                       caster->width * 0.5f);
                        int kk = ifloor(caster->pivotK -
                                        (qx * caster->sin_ - qy * caster->cos_) * caster->along +
                                        0.5f);
                        if(i >= 0 && kk >= 0 && i < caster->width && kk < caster->length &&
                           caster->footprint[kk * caster->width + i] == 1)
                            shaded = true;
                    }
                }
                topCol = shaded ? fTopShade[mat] : fTopLit[mat];
                sideCol = shaded ? fSideShade[mat] : fSideLit[mat];
                if(mat < WATER_BELOW) {
                    if(mat == MAT_SURF) {
                        if(((hash_cell(gx, gy) + surf) & 255) < 110)
                            topCol = shaded ? fTopShade[MAT_SHALLOW] : fFoam;
                    } else if(!shaded && crisp && ((hash_cell(gx >> 1, gy) + twinkle) & 255) < 2) {
                        topCol = fGlint;
                    }
                    sideCol = topCol;
                }
                cacheTop = topCol;
                cacheSide = sideCol;
                shadeGx = gx;
                shadeGy = gy;
            }
            if(wall < edge) {
                if(wall < 0) wall = 0;
                for(int y = wall, o = wall * W + px; y < edge; y++, o += W) {
                    if(color[o] == EMPTY_COLOR) {
                        color[o] = sideCol;
                        zbuf[o] = dq;
                    }
                }
                edge = wall;
            }
            if(top < edge) {
                int y0 = top < 0 ? 0 : top;
                for(int y = y0, o = y0 * W + px; y < edge; y++, o += W) {
                    if(color[o] == EMPTY_COLOR) {
                        color[o] = topCol;
                        zbuf[o] = dq;
                    }
                }
                edge = top;
            }
            skyline[px] = edge;
        }
    }
}

#undef rowsNow
#undef rowsPrev
#undef skyline
#undef fTopLit
#undef fTopShade
#undef fSideLit
#undef fSideShade
#undef fFoam
#undef fGlint
#undef fCloudUnder
#undef fCloudTop
#undef fCloudSide
#undef fogLevel
#undef castMinGx
#undef castMaxGx
#undef castMinGy
#undef castMaxGy
#undef DRAW_FN
#undef CAT
#undef CAT_
