#pragma once
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <string>
#include <cstdlib>
#include <algorithm>

// Block-cached reader for the five 480x480 int16 main-map layers
// (earth.002, surface.002, building.002, buildx.002, buildy.002).
// Replaces the former in-RAM MapSquare<Object>/MapSquareInt copies (~9 MB)
// with a small static cache (~48 KB) backed by the files on SD.
class MainMapData
{
public:
    enum { EARTH = 0, SURFACE = 1, BUILDING = 2, BUILDX = 3, BUILDY = 4, LAYERS = 5 };
    static const int W = 480;
    static const int BS = 32;
    static const int NB = (W + BS - 1) / BS;
    static const int MAX_SLOTS = 4;
    int slots_ = 0;               // actual number of cached blocks (chosen at open() by available RAM)

    bool open(const std::string& dir)
    {
        static const char* names[LAYERS] = { "earth.002", "surface.002", "building.002", "buildx.002", "buildy.002" };
        close();
        bool ok = true;
        // adv_kys: keep only the file paths; FATFS file descriptors cost 4 KB each
        for (int i = 0; i < LAYERS; i++)
        {
            paths_[i] = dir + names[i];
            std::FILE* f = std::fopen(paths_[i].c_str(), "rb");
            if (!f) { ok = false; } else { std::fclose(f); }
        }
        // choose as many cache slots as the free heap allows (1 slot = 2 KB)
        slots_ = 0;
        for (int n = MAX_SLOTS; n >= 2; n--)
        {
            data_ = (int16_t*)std::malloc((size_t)n * BS * BS * sizeof(int16_t));
            if (data_) { slots_ = n; break; }
        }
        for (int i = 0; i < slots_; i++) { slotLayer_[i] = -1; slotBlock_[i] = -1; slotAge_[i] = 0; }
        clock_ = 0;
        return ok;
    }

    void close()
    {
        if (data_) { std::free(data_); data_ = nullptr; }
        slots_ = 0;
    }

    int16_t raw(int layer, int x, int y)
    {
        if (x < 0 || y < 0 || x >= W || y >= W) { return 0; }
        if (slots_ == 0) { return 0; }
        int bx = x / BS, by = y / BS;
        int block = by * NB + bx;
        for (int i = 0; i < slots_; i++)
        {
            if (slotLayer_[i] == layer && slotBlock_[i] == block)
            {
                slotAge_[i] = ++clock_;
                return data_[(size_t)i * BS * BS + (y % BS) * BS + (x % BS)];
            }
        }
        int s = -1;
        for (int i = 0; i < slots_; i++) { if (slotLayer_[i] < 0) { s = i; break; } }
        if (s < 0)
        {
            uint32_t best = 0xFFFFFFFFu;
            for (int i = 0; i < slots_; i++) { if (slotAge_[i] < best) { best = slotAge_[i]; s = i; } }
        }
        loadBlock(s, layer, bx, by, block);
        slotAge_[s] = ++clock_;
        return data_[(size_t)s * BS * BS + (y % BS) * BS + (x % BS)];
    }

    // picture id for the 3 picture layers (same semantics as divide2: /2)
    int pic(int layer, int x, int y) { return raw(layer, x, y) / 2; }
    int bx(int x, int y) { return raw(BUILDX, x, y); }
    int by(int x, int y) { return raw(BUILDY, x, y); }

private:
    void loadBlock(int s, int layer, int bx, int by, int block)
    {
        slotLayer_[s] = layer;
        slotBlock_[s] = block;
        int16_t* dst = data_ + (size_t)s * BS * BS;
        FILE* f = paths_[layer].empty() ? nullptr : std::fopen(paths_[layer].c_str(), "rb");
        if (!f) { std::memset(dst, 0, BS * BS * sizeof(int16_t)); return; }
        int x0 = bx * BS, y0 = by * BS;
        int n = std::min(BS, W - x0);
        for (int r = 0; r < BS; r++)
        {
            int y = y0 + r;
            if (y >= W) { std::memset(dst + r * BS, 0, BS * sizeof(int16_t)); continue; }
            long off = ((long)y * W + x0) * (long)sizeof(int16_t);
            std::fseek(f, off, SEEK_SET);
            size_t got = std::fread(dst + r * BS, sizeof(int16_t), n, f);
            if ((int)got < BS) { std::memset(dst + r * BS + got, 0, (BS - (int)got) * sizeof(int16_t)); }
        }
        std::fclose(f);
    }

    std::string paths_[LAYERS];
    int16_t* data_ = nullptr;
    int slotLayer_[MAX_SLOTS];
    int slotBlock_[MAX_SLOTS];
    uint32_t slotAge_[MAX_SLOTS];
    uint32_t clock_ = 0;
};
