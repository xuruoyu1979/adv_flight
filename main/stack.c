#include "game.h"

#define REACH 0.53f

static inline void mask_set(uint8_t* m, int o) {
    m[o >> 3] |= (uint8_t)(1u << (o & 7));
}
static inline void mask_clr(uint8_t* m, int o) {
    m[o >> 3] &= (uint8_t)~(1u << (o & 7));
}
static inline int mask_get(const uint8_t* m, int o) {
    return (m[o >> 3] >> (o & 7)) & 1;
}

static inline int hash2(int x, int y) {
    uint32_t h = ((uint32_t)x * 0x27d4eb2dU) ^ ((uint32_t)y * 0x165667b1U);
    h = (h ^ (h >> 15)) * 0x85ebca6bU;
    h ^= h >> 13;
    return (int)(h & 255);
}

void stack_axes(float yaw, float roll, float pitch, Axes* out) {
    float sy = sinf(yaw), cy = cosf(yaw);
    float sr = sinf(roll), cr = cosf(roll);
    float sp = sinf(pitch), cp = cosf(pitch);
    out->rx = cy * cr;
    out->ry = sy * cr;
    out->rz = -sr;
    float lx = cy * sr, ly = sy * sr, lz = cr;
    out->fx = sy * cp + lx * sp;
    out->fy = -cy * cp + ly * sp;
    out->fz = lz * sp;
    out->ux = lx * cp - sy * sp;
    out->uy = ly * cp + cy * sp;
    out->uz = lz * cp;
}

static void draw_flames(Fb* fb, const Cam* cam, const Model* model, const Pose* pose, float time,
                        float rA, float rD, float rZ, float fA, float fD, float fZ, float uA,
                        float uD, float uZ, float cA, float cD, float cZ) {
    float power = pose->thrust;
    if(power <= 0.02f || pose->spread > 2.5f || pose->solid < 0.5f) return;
    int W = fb->width, H = fb->height;
    uint32_t* color = fb->color;
    int16_t* zbuf = fb->depth;
    const float persp = cam->persp, tilt = cam->tilt, zoom = cam->zoom, cx = cam->cx,
                cy = cam->cy;
    int frame = (int)(time * 24.0f);
    int discs = (int)ceilf((3 + 8 * power) * 2);
    for(int n = 0; n < model->nozzleCount; n++) {
        float na = model->nozzleA[n], nb = model->nozzleB[n], nz = model->nozzleZ[n];
        float bA = cA + nz * uA;
        float bD = cD + nz * uD;
        float bZ = cZ + nz * uZ;
        for(int i = 0; i < discs; i++) {
            float along = (float)i / discs;
            float jitter = hash2(i + n * 97, frame) / 255.0f;
            float radius = model->nozzleRadius * (1 - along) * (0.8f + 0.5f * jitter);
            if(radius < 0.25f) continue;
            float b = nb - i * 0.5f;
            for(float off = -radius; off <= radius; off += 0.5f) {
                float a = na + off;
                float D = bD + a * rD + b * fD;
                float den = 1 + persp * D;
                if(den < 0.2f) continue;
                float k = zoom * fast_recip(den);
                float cool = along * 3.4f + (fabsf(off) / radius) * 1.4f + jitter * 0.6f - power;
                int ci = cool < 0 ? 0 : cool >= 4 ? 4 : (int)cool;
                uint32_t col = model->flame[ci];
                int px = js_round(cx + k * (bA + a * rA + b * fA));
                int py = js_round(cy - k * (bZ + a * rZ + b * fZ + tilt * D));
                int16_t dq = depth_pack(D - 1.0f);
                int size = (int)ceilf(k * pose->scale * 0.55f);
                if(size < 1) size = 1;
                for(int y = py; y < py + size; y++) {
                    for(int x = px; x < px + size; x++) {
                        if(x < 0 || y < 0 || x >= W || y >= H) continue;
                        int o = y * W + x;
                        if(zbuf[o] >= dq) color[o] = col;
                    }
                }
            }
        }
    }
}

void draw_stack(Fb* fb, const Cam* cam, const Model* model, const Pose* pose, float time) {
    int W = fb->width, H = fb->height;
    uint32_t* color = fb->color;
    int16_t* zbuf = fb->depth;
    uint8_t* mask = fb->mask;
    float sn = cam->sin_, cs = cam->cos_, persp = cam->persp, tilt = cam->tilt,
          zoom = cam->zoom, cx = cam->cx, cy = cam->cy;
    float s = pose->scale;
    float solid = pose->solid;
    if(solid <= 0) return;
    int ink = solid >= 1 ? 16 : (int)(solid * 16);
    Axes AX;
    stack_axes(pose->yaw, pose->roll, pose->pitch, &AX);

    float rA = (AX.rx * cs + AX.ry * sn) * s;
    float rD = (AX.rx * sn - AX.ry * cs) * s;
    float rZ = AX.rz * s;
    float fA = (AX.fx * cs + AX.fy * sn) * s;
    float fD = (AX.fx * sn - AX.fy * cs) * s;
    float fZ = AX.fz * s;
    float uA = (AX.ux * cs + AX.uy * sn) * s;
    float uD = (AX.ux * sn - AX.uy * cs) * s;
    float uZ = AX.uz * s;
    float dx = pose->x - cam->x, dy = pose->y - cam->y;
    float cA = dx * cs + dy * sn;
    float cD = dx * sn - dy * cs;
    float cZ = pose->z - cam->alt;
    float den0 = 1 + persp * cD;
    if(den0 < 0.2f) return;
    float inv_den0 = fast_recip(den0);
    float k0 = zoom * inv_den0;
    float inv_k0 = den0 * fast_recip(zoom);

    float rx = k0 * rA;
    float ry = -k0 * (rZ + tilt * rD);
    float fx = k0 * fA;
    float fy = -k0 * (fZ + tilt * fD);
    float det = rx * fy - fx * ry;
    bool edgeOn = fabsf(det) < 0.04f * k0 * k0 * s * s;
    float iux = fy / det, iuy = -fx / det, ivx = -ry / det, ivy = rx / det;
    float halfX = (fabsf(rx) + fabsf(fx)) * REACH;
    float halfY = (fabsf(ry) + fabsf(fy)) * REACH;

    bool flamesInFront = fD > 0;
    if(!flamesInFront)
        draw_flames(fb, cam, model, pose, time, rA, rD, rZ, fA, fD, fZ, uA, uD, uZ, cA, cD, cZ);

    float eye;
    if(persp < 1e-6f)
        eye = tilt * uZ - uD >= 0 ? 1e9f : -1e9f;
    else
        eye = (-cA * uA + (-1 / persp - cD) * uD + (tilt / persp - cZ) * uZ) / (s * s);

    int layers = model->height;
    int order[16];
    float rank[16];
    for(int n = 0; n < layers; n++) {
        order[n] = n;
        rank[n] = fabsf((n - model->pivotZ) * pose->spread - eye);
    }
    for(int i = 1; i < layers; i++) {
        int n = order[i];
        int j = i - 1;
        while(j >= 0 && rank[order[j]] < rank[n]) {
            order[j + 1] = order[j];
            j--;
        }
        order[j + 1] = n;
    }

    int minX = W, minY = H, maxX = -1, maxY = -1;
    const bool ortho = persp < 1e-6f;
    const float orthoSize = zoom * inv_k0;
    for(int n = 0; n < layers; n++) {
        const StackLayer* layer = &model->layers[order[n]];
        int count = layer->count;
        if(count == 0) continue;
        float lift = (order[n] - model->pivotZ) * pose->spread;
        float bA = cA + lift * uA;
        float bD = cD + lift * uD;
        float bZ = cZ + lift * uZ;
        for(int v = 0; v < count; v++) {
            float a = (float)layer->a[v];
            float b = (float)layer->b[v];
            float D = bD + a * rD + b * fD;
            float k, inv, size;
            if(ortho) {
                k = zoom;
                inv = inv_den0;
                size = orthoSize;
            } else {
                float den = 1 + persp * D;
                if(den < 0.2f) continue;
                k = zoom * fast_recip(den);
                inv = den * inv_den0;
                size = k * inv_k0;
            }
            float sx = cx + k * (bA + a * rA + b * fA);
            float sy = cy - k * (bZ + a * rZ + b * fZ + tilt * D);
            uint32_t col = model->colors[layer->c[v]];
            int16_t near = depth_pack(D - 1.0f);
            int px = js_round(sx);
            int py = js_round(sy);
            if(px >= 0 && py >= 0 && px < W && py < H) {
                int o = py * W + px;
                if(zbuf[o] >= near) {
                    if(ink == 16 || ink > BAYER4[((py & 3) << 2) | (px & 3)]) color[o] = col;
                    mask_set(mask, o);
                }
                if(px < minX) minX = px;
                if(px > maxX) maxX = px;
                if(py < minY) minY = py;
                if(py > maxY) maxY = py;
            }
            if(edgeOn) continue;
            int x0 = js_ceil(sx - halfX * size);
            int x1 = js_floor(sx + halfX * size);
            int y0 = js_ceil(sy - halfY * size);
            int y1 = js_floor(sy + halfY * size);
            if(x0 < 0) x0 = 0;
            if(y0 < 0) y0 = 0;
            if(x1 >= W) x1 = W - 1;
            if(y1 >= H) y1 = H - 1;
            for(int y = y0; y <= y1; y++) {
                float ey = y - sy;
                for(int x = x0; x <= x1; x++) {
                    float ex = x - sx;
                    float u = (ex * iux + ey * iuy) * inv;
                    if(u < -REACH || u > REACH) continue;
                    float w = (ex * ivx + ey * ivy) * inv;
                    if(w < -REACH || w > REACH) continue;
                    int o = y * W + x;
                    if(zbuf[o] < near) continue;
                    if(ink == 16 || ink > BAYER4[((y & 3) << 2) | (x & 3)]) color[o] = col;
                    mask_set(mask, o);
                }
            }
            if(x0 < minX) minX = x0;
            if(x1 > maxX) maxX = x1;
            if(y0 < minY) minY = y0;
            if(y1 > maxY) maxY = y1;
        }
    }

    if(maxX >= 0) {
        int16_t cNear = depth_pack(cD - 2.0f);
        minX = clampi(minX - 1, 1, W - 1);
        minY = clampi(minY - 1, 1, H - 1);
        maxX = clampi(maxX + 1, 0, W - 2);
        maxY = clampi(maxY + 1, 0, H - 2);
        for(int y = minY; y <= maxY; y++) {
            int o = y * W + minX;
            for(int x = minX; x <= maxX; x++, o++) {
                if(mask_get(mask, o) == 0 &&
                   (mask_get(mask, o - 1) | mask_get(mask, o + 1) | mask_get(mask, o - W) |
                    mask_get(mask, o + W)) == 1 &&
                   zbuf[o] >= cNear) {
                    if(ink == 16 || ink > BAYER4[((y & 3) << 2) | (x & 3)]) color[o] = model->outline;
                }
            }
        }
        for(int y = minY - 1; y <= maxY + 1; y++) {
            int from = y * W + minX - 1;
            int to = y * W + maxX + 2;
            if(to <= from) continue;
            int b0 = from >> 3, b1 = (to - 1) >> 3;
            if(b0 == b1) {
                mask[b0] &= (uint8_t)~(((1u << (to - from)) - 1u) << (from & 7));
            } else {
                mask[b0] &= (uint8_t)~(0xFFu << (from & 7));
                if(b1 > b0 + 1) memset(&mask[b0 + 1], 0, b1 - b0 - 1);
                mask[b1] &= (uint8_t)~(0xFFu >> (7 - ((to - 1) & 7)));
            }
        }
    }

    if(flamesInFront)
        draw_flames(fb, cam, model, pose, time, rA, rD, rZ, fA, fD, fZ, uA, uD, uZ, cA, cD, cZ);
}
