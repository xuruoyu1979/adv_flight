// Ported from sprite-stack-kit examples/starter/src/stack.js
#pragma once
#include "kit.h"
#include "camera.h"
#include "model.h"
#include "kit.h"

struct StackAxes {
    float rx = 0, ry = 0, rz = 0;
    float fx = 0, fy = 0, fz = 0;
    float ux = 0, uy = 0, uz = 0;
};

static inline StackAxes stackAxes(float yaw, float roll, float pitch) {
    StackAxes o;
    float sy = sinf(yaw), cy = cosf(yaw);
    float sr = sinf(roll), cr = cosf(roll);
    float sp = sinf(pitch), cp = cosf(pitch);
    o.rx = cy * cr; o.ry = sy * cr; o.rz = -sr;
    float lx = cy * sr, ly = sy * sr, lz = cr;
    o.fx = sy * cp + lx * sp;
    o.fy = -cy * cp + ly * sp;
    o.fz = lz * sp;
    o.ux = lx * cp - sy * sp;
    o.uy = ly * cp + cy * sp;
    o.uz = lz * cp;
    return o;
}

struct Pose {
    float x = 0, y = 0, z = 0;
    float yaw = 0, roll = 0, pitch = 0;
    float scale = 1, spread = 1, thrust = 0.35f, solid = 1;
};

static constexpr float STACK_REACH = 0.53f;

static void drawFlames(Framebuffer& fb, const Camera& cam, const Model& model, const Pose& pose, float time,
                       float rA, float rD, float rZ, float fA, float fD, float fZ,
                       float uA, float uD, float uZ, float cA, float cD, float cZ) {
    float power = pose.thrust;
    if (power <= 0.02f || pose.spread > 2.5f || pose.solid < 0.5f) return;
    int W = fb.width, H = fb.height;
    uint32_t* color = fb.color.data();
    int16_t* zbuf = fb.depth.data();
    float persp = cam.persp, tilt = cam.tilt, zoom = cam.zoom, cx = cam.cx, cy = cam.cy;
    int frame = (int)(time * 24.0f);
    int discs = fastCeil((3.0f + 8.0f * power) * 2.0f);
    for (int n = 0; n < model.nozzleCount; ++n) {
        const NozzlePos& nozzle = model.nozzles[n];
        float bA = cA + nozzle.z * uA;
        float bD = cD + nozzle.z * uD;
        float bZ = cZ + nozzle.z * uZ;
        for (int i = 0; i < discs; ++i) {
            float along = (float)i / (float)discs;
            float jitter = hash2i(i + n * 97, frame) / 255.0f;
            float radius = model.nozzleRadius * (1.0f - along) * (0.8f + 0.5f * jitter);
            if (radius < 0.25f) continue;
            float b = nozzle.b - i * 0.5f;
            for (float off = -radius; off <= radius; off += 0.5f) {
                float a = nozzle.a + off;
                float D = bD + a * rD + b * fD;
                float den = 1.0f + persp * D;
                if (den < 0.2f) continue;
                float k = zoom * wf_recip(den);
                float cool = along * 3.4f + (fabsf(off) / radius) * 1.4f + jitter * 0.6f - power;
                int ci = cool < 0.0f ? 0 : cool >= 4.0f ? 4 : (int)cool;
                uint32_t col = model.flame[ci];
                int px = jsround(cx + k * (bA + a * rA + b * fA));
                int py = jsround(cy - k * (bZ + a * rZ + b * fZ + tilt * D));
                int size = imax(1, fastCeil(k * pose.scale * 0.55f));
                for (int y = py; y < py + size; ++y) {
                    for (int x = px; x < px + size; ++x) {
                        if (x < 0 || y < 0 || x >= W || y >= H) continue;
                        int o = y * W + x;
                        if (zbuf[o] >= depth_pack(D - 1.0f)) color[o] = col;
                    }
                }
            }
        }
    }
}

static void drawStack(Framebuffer& fb, const Camera& cam, const Model& model, const Pose& pose, float time) {
    int W = fb.width, H = fb.height;
    uint32_t* color = fb.color.data();
    int16_t* zbuf = fb.depth.data();
    uint8_t* mask = fb.mask.data();
    float sinv = cam.sinv, cosv = cam.cosv, persp = cam.persp, tilt = cam.tilt, zoom = cam.zoom, cx = cam.cx, cy = cam.cy;
    float s = pose.scale;
    float solid = pose.solid;
    if (solid <= 0.0f) return;
    int ink = solid >= 1.0f ? 16 : (int)(solid * 16.0f);
    StackAxes AX = stackAxes(pose.yaw, pose.roll, pose.pitch);

    float rA = (AX.rx * cosv + AX.ry * sinv) * s;
    float rD = (AX.rx * sinv - AX.ry * cosv) * s;
    float rZ = AX.rz * s;
    float fA = (AX.fx * cosv + AX.fy * sinv) * s;
    float fD = (AX.fx * sinv - AX.fy * cosv) * s;
    float fZ = AX.fz * s;
    float uA = (AX.ux * cosv + AX.uy * sinv) * s;
    float uD = (AX.ux * sinv - AX.uy * cosv) * s;
    float uZ = AX.uz * s;
    float dx = pose.x - cam.x;
    float dy = pose.y - cam.y;
    float cA = dx * cosv + dy * sinv;
    float cD = dx * sinv - dy * cosv;
    float cZ = pose.z - cam.alt;
    float den0 = 1.0f + persp * cD;
    if (den0 < 0.2f) return;
    float inv_den0 = wf_recip(den0);
    float k0 = zoom * inv_den0;
    float inv_k0 = den0 * wf_recip(zoom);

    float rx = k0 * rA;
    float ry = -k0 * (rZ + tilt * rD);
    float fx = k0 * fA;
    float fy = -k0 * (fZ + tilt * fD);
    float det = rx * fy - fx * ry;
    bool edgeOn = fabsf(det) < 0.04f * k0 * k0 * s * s;
    float inv_det = wf_recip(det);
    float iux = fy * inv_det;
    float iuy = -fx * inv_det;
    float ivx = -ry * inv_det;
    float ivy = rx * inv_det;
    float halfX = (fabsf(rx) + fabsf(fx)) * STACK_REACH;
    float halfY = (fabsf(ry) + fabsf(fy)) * STACK_REACH;

    bool flamesInFront = fD > 0.0f;
    if (!flamesInFront)
        drawFlames(fb, cam, model, pose, time, rA, rD, rZ, fA, fD, fZ, uA, uD, uZ, cA, cD, cZ);

    float eye;
    if (persp < 1e-6f) eye = (tilt * uZ - uD) >= 0.0f ? 1e9f : -1e9f;
    else eye = (-cA * uA + (-1.0f / persp - cD) * uD + (tilt / persp - cZ) * uZ) / (s * s);

    int nlayers = (int)model.layers.size();
    static std::vector<int> order;
    static std::vector<float> rank;
    order.resize(nlayers);
    rank.resize(nlayers);
    for (int n = 0; n < nlayers; ++n) {
        order[n] = n;
        rank[n] = fabsf((n - model.pivotZ) * pose.spread - eye);
    }
    for (int i = 1; i < nlayers; ++i) {
        int n = order[i];
        int j = i - 1;
        while (j >= 0 && rank[order[j]] < rank[n]) {
            order[j + 1] = order[j];
            --j;
        }
        order[j + 1] = n;
    }

    int minX = W, minY = H, maxX = -1, maxY = -1;
    const bool ortho = persp < 1e-6f;
    const float orthoSize = zoom * inv_k0;
    for (int n = 0; n < nlayers; ++n) {
        const ModelLayer& layer = model.layers[order[n]];
        int count = (int)layer.c.size();
        if (count == 0) continue;
        float lift = (order[n] - model.pivotZ) * pose.spread;
        float bA = cA + lift * uA;
        float bD = cD + lift * uD;
        float bZ = cZ + lift * uZ;
        for (int v = 0; v < count; ++v) {
            float a = layer.a[v];
            float b = layer.b[v];
            float D = bD + a * rD + b * fD;
            float k, inv, size;
            if (ortho) {
                k = zoom;
                inv = inv_den0;
                size = orthoSize;
            } else {
                float den = 1.0f + persp * D;
                if (den < 0.2f) continue;
                k = zoom * wf_recip(den);
                inv = den * inv_den0;
                size = k * inv_k0;
            }
            float sx = cx + k * (bA + a * rA + b * fA);
            float sy = cy - k * (bZ + a * rZ + b * fZ + tilt * D);
            uint32_t col = model.colors[layer.c[v]];
            int16_t near = depth_pack(D - 1.0f);
            int px = jsround(sx);
            int py = jsround(sy);
            if (px >= 0 && py >= 0 && px < W && py < H) {
                int o = py * W + px;
                if (zbuf[o] >= near) {
                    if (ink == 16 || ink > BAYER4[((py & 3) << 2) | (px & 3)]) color[o] = col;
                    mask_set(mask, o);
                }
                if (px < minX) minX = px;
                if (px > maxX) maxX = px;
                if (py < minY) minY = py;
                if (py > maxY) maxY = py;
            }
            if (edgeOn) continue;
            int x0 = fastCeil(sx - halfX * size);
            int x1 = fastFloor(sx + halfX * size);
            int y0 = fastCeil(sy - halfY * size);
            int y1 = fastFloor(sy + halfY * size);
            if (x0 < 0) x0 = 0;
            if (y0 < 0) y0 = 0;
            if (x1 >= W) x1 = W - 1;
            if (y1 >= H) y1 = H - 1;
            for (int y = y0; y <= y1; ++y) {
                float ey = y - sy;
                for (int x = x0; x <= x1; ++x) {
                    float ex = x - sx;
                    float u = (ex * iux + ey * iuy) * inv;
                    if (u < -STACK_REACH || u > STACK_REACH) continue;
                    float w = (ex * ivx + ey * ivy) * inv;
                    if (w < -STACK_REACH || w > STACK_REACH) continue;
                    int o = y * W + x;
                    if (zbuf[o] < near) continue;
                    if (ink == 16 || ink > BAYER4[((y & 3) << 2) | (x & 3)]) color[o] = col;
                    mask_set(mask, o);
                }
            }
            if (x0 < minX) minX = x0;
            if (x1 > maxX) maxX = x1;
            if (y0 < minY) minY = y0;
            if (y1 > maxY) maxY = y1;
        }
    }

    if (maxX >= 0) {
        int16_t cNear = depth_pack(cD - 2.0f);
        minX = imax(1, minX - 1);
        minY = imax(1, minY - 1);
        maxX = imin(W - 2, maxX + 1);
        maxY = imin(H - 2, maxY + 1);
        for (int y = minY; y <= maxY; ++y) {
            int o = y * W + minX;
            for (int x = minX; x <= maxX; ++x, ++o) {
                if (mask_get(mask, o) == 0 &&
                    (mask_get(mask, o - 1) | mask_get(mask, o + 1) | mask_get(mask, o - W) |
                     mask_get(mask, o + W)) == 1 &&
                    zbuf[o] >= cNear) {
                    if (ink == 16 || ink > BAYER4[((y & 3) << 2) | (x & 3)]) color[o] = model.outline;
                }
            }
        }
        for (int y = minY - 1; y <= maxY + 1; ++y) {
            int from = y * W + minX - 1;
            int to = y * W + maxX + 2;
            if (to <= from) continue;
            int b0 = from >> 3, b1 = (to - 1) >> 3;
            if (b0 == b1) {
                mask[b0] &= (uint8_t)~(((1u << (to - from)) - 1u) << (from & 7));
            } else {
                mask[b0] &= (uint8_t)~(0xFFu << (from & 7));
                if (b1 > b0 + 1) memset(&mask[b0 + 1], 0, b1 - b0 - 1);
                mask[b1] &= (uint8_t)~(0xFFu >> (7 - ((to - 1) & 7)));
            }
        }
    }

    if (flamesInFront)
        drawFlames(fb, cam, model, pose, time, rA, rD, rZ, fA, fD, fZ, uA, uD, uZ, cA, cD, cZ);
}
