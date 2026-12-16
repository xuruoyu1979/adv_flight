// Ported from sprite-stack-kit examples/starter/src/roll.js
#pragma once
#include "kit.h"

struct Sheet : Framebuffer {
    int cx = 0, cy = 0;
};

static void sizeSheet(Sheet& sheet, int width, int height) {
    int side = (int)ceilf(sqrtf((float)(width * width + height * height))) + 4;
    sheet.resize(side, side);
}

static void fitSheet(Sheet& sheet, int width, int height, float cx, float cy, float angle) {
    float cosv = cosf(angle), sinv = sinf(angle);
    float left = 0, right = 0, top = 0, bottom = 0;
    for (int corner = 0; corner < 4; ++corner) {
        float x = (corner & 1 ? (float)width : 0.0f) - cx;
        float y = (corner & 2 ? (float)height : 0.0f) - cy;
        float u = x * cosv - y * sinv;
        float v = x * sinv + y * cosv;
        if (u < left) left = u;
        if (u > right) right = u;
        if (v < top) top = v;
        if (v > bottom) bottom = v;
    }
    sheet.cx = (int)ceilf(-left) + 1;
    sheet.cy = (int)ceilf(-top) + 1;
    sheet.width = sheet.cx + (int)ceilf(right) + 1;
    sheet.height = sheet.cy + (int)ceilf(bottom) + 1;
    // Keep the backing storage; fitSheet only narrows the active region (like the JS version).
    if ((size_t)sheet.width * sheet.height > sheet.color.size()) {
        size_t n = (size_t)sheet.width * sheet.height;
        sheet.color.resize(n);
        sheet.depth.resize(n);
        sheet.mask.resize((n + 7) / 8);
    }
}

static void pasteRolled(Framebuffer& fb, const Sheet& sheet, float cx, float cy, float angle) {
    int W = fb.width, H = fb.height;
    uint32_t* out = fb.color.data();
    const uint32_t* from = sheet.color.data();
    int stride = sheet.width;
    int sheetH = sheet.height;
    float cosv = cosf(angle), sinv = sinf(angle);
    const int FIX = 12;
    const float F = (float)(1 << FIX);
    int cosQ = (int)lrintf(cosv * F);
    int sinQ = (int)lrintf(sinv * F);
    int uRow = (int)lrintf((sheet.cx + 0.5f - cx * cosv + cy * sinv) * F);
    int vRow = (int)lrintf((sheet.cy + 0.5f - cx * sinv - cy * cosv) * F);
    int uStepX = cosQ, vStepX = sinQ;
    int uStepY = -sinQ, vStepY = cosQ;
    int o = 0;
    for (int y = 0; y < H; ++y) {
        int u = uRow, v = vRow;
        int curVi = -1000000;
        const uint32_t* rowPtr = from;
        for (int x = 0; x < W; ++x, o++, u += uStepX, v += vStepX) {
            int ui = u >> FIX, vi = v >> FIX;
            if (vi != curVi) {
                if (vi < 0) vi = 0; else if (vi >= sheetH) vi = sheetH - 1;
                curVi = vi;
                rowPtr = from + (size_t)vi * stride;
            }
            if (ui < 0) ui = 0; else if (ui >= stride) ui = stride - 1;
            out[o] = rowPtr[ui];
        }
        uRow += uStepY;
        vRow += vStepY;
    }
}
