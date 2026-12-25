#pragma once
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <string>
#include <cstdlib>
#include <algorithm>

#ifdef ESP_PLATFORM
#include <esp_partition.h>
#endif

// adv_kys: reader for the five 480x480 int16 main-map layers (earth, surface,
// building, buildx, buildy) + the mmap tile textures.
//
// On the Cardputer ADV (no PSRAM) the data lives in the flash partition
// `kysdata` and is accessed through esp_partition_mmap: the pointers below
// point straight into flash, zero RAM and zero SD traffic (the same trick
// PAL uses for its maps on this target).  If the partition is missing the
// old SD-file block cache is used instead.
class MainMapData
{
public:
    // static view of the mmap texture table so TextureManager can resolve the
    // "mmap" group straight from flash without touching MainScene
    static const uint8_t* s_tex_index;
    static const uint8_t* s_tex_data;
    static uint32_t s_tex_count;
    static const uint8_t* s_tex_off;     // mmap index.ka: count*(int16 dx, int16 dy)
    enum { EARTH = 0, SURFACE = 1, BUILDING = 2, BUILDX = 3, BUILDY = 4, LAYERS = 5 };
    static const int W = 480;
    static const int BS = 32;
    static const int NB = (W + BS - 1) / BS;
    static const int MAX_SLOTS = 4;
    int slots_ = 0;               // SD fallback cache slots (only used without the flash pack)

    // ---- flash pack (kysdata partition) ----
    bool has_pack = false;
    const int16_t* earth_ = nullptr;     // 480*480 raw
    const int16_t* surface_ = nullptr;
    const int16_t* building_ = nullptr;
    const uint8_t* sparse_bx_ = nullptr; // u32 n; n*(u32 cell, int16 val)
    const uint8_t* sparse_by_ = nullptr;
    const uint8_t* tex_index_ = nullptr; // tex_count * (u32 offset from file start, u32 size)
    const uint8_t* tex_data_ = nullptr;
    uint32_t tex_count_ = 0;

    bool open(const std::string& dir)
    {
        close();
        if (openFlashPack())
        {
            return true;
        }
        return openSd(dir);
    }

    void close()
    {
#ifdef ESP_PLATFORM
        if (mapped_) { esp_partition_munmap(mmap_handle_); mapped_ = false; }
#endif
        has_pack = false;
        s_tex_index = nullptr; s_tex_data = nullptr; s_tex_count = 0; s_tex_off = nullptr;
        earth_ = surface_ = building_ = nullptr;
        sparse_bx_ = sparse_by_ = tex_index_ = tex_data_ = nullptr;
        tex_count_ = 0;
        if (data_) { std::free(data_); data_ = nullptr; }
        slots_ = 0;
    }

    int16_t raw(int layer, int x, int y)
    {
        if (x < 0 || y < 0 || x >= W || y >= W) { return 0; }
        if (has_pack)
        {
            if (layer == EARTH && earth_) return earth_[(size_t)y * W + x];
            if (layer == SURFACE && surface_) return surface_[(size_t)y * W + x];
            if (layer == BUILDING && building_) return building_[(size_t)y * W + x];
            if (layer == BUILDX) return sparseGet(sparse_bx_, x, y);
            if (layer == BUILDY) return sparseGet(sparse_by_, x, y);
            return 0;
        }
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
    // (static members are defined out-of-line in MainScene.cpp)

    // binary search in the sparse (u32 cell, int16 val) table
    static int16_t sparseGet(const uint8_t* tab, int x, int y)
    {
        if (!tab) return 0;
        uint32_t n = 0;
        std::memcpy(&n, tab, 4);
        uint32_t target = (uint32_t)y * W + x;
        const uint8_t* p = tab + 4;
        uint32_t lo = 0, hi = n;
        while (lo < hi)
        {
            uint32_t mid = (lo + hi) >> 1;
            uint32_t cell = 0;
            std::memcpy(&cell, p + (size_t)mid * 6, 4);
            if (cell == target)
            {
                int16_t v = 0;
                std::memcpy(&v, p + (size_t)mid * 6 + 4, 2);
                return v;
            }
            if (cell < target) lo = mid + 1; else hi = mid;
        }
        return 0;
    }

    bool openFlashPack()
    {
#ifdef ESP_PLATFORM
        const esp_partition_t* part = esp_partition_find_first(
            ESP_PARTITION_TYPE_DATA, (esp_partition_subtype_t)0x40, "kysdata");
        if (!part) return false;
        const void* p = nullptr;
        if (esp_partition_mmap(part, 0, part->size, ESP_PARTITION_MMAP_DATA, &p, &mmap_handle_) != ESP_OK)
            return false;
        mapped_ = true;
        const uint8_t* b = (const uint8_t*)p;
        if (std::memcmp(b, "KYSDMAP1", 8) != 0) return false;
        uint32_t v = 0, earth_off = 0, surface_off = 0, building_off = 0, bx_off = 0, by_off = 0;
        uint32_t ti_off = 0, tc = 0, td_off = 0, td_size = 0;
        std::memcpy(&v, b + 8, 4);
        if (v != 1) return false;
        std::memcpy(&earth_off, b + 16, 4);
        std::memcpy(&surface_off, b + 20, 4);
        std::memcpy(&building_off, b + 24, 4);
        std::memcpy(&bx_off, b + 28, 4);
        std::memcpy(&by_off, b + 32, 4);
        std::memcpy(&ti_off, b + 36, 4);
        std::memcpy(&tc, b + 40, 4);
        std::memcpy(&td_off, b + 44, 4);
        std::memcpy(&td_size, b + 48, 4);
        uint32_t off_off = 0, off_size = 0;
        std::memcpy(&off_off, b + 52, 4);
        std::memcpy(&off_size, b + 56, 4);
        (void)off_size;
        (void)td_size;
        if (earth_off == 0 || surface_off == 0 || building_off == 0 || ti_off == 0 || td_off == 0) return false;
        earth_ = (const int16_t*)(b + earth_off);
        surface_ = (const int16_t*)(b + surface_off);
        building_ = (const int16_t*)(b + building_off);
        sparse_bx_ = b + bx_off;
        sparse_by_ = b + by_off;
        tex_index_ = b + ti_off;
        tex_count_ = tc;
        tex_data_ = b + td_off;
        s_tex_index = tex_index_; s_tex_data = tex_data_; s_tex_count = tex_count_;
        s_tex_off = off_off ? (b + off_off) : nullptr;
        has_pack = true;
        return true;
#else
        return false;
#endif
    }

    bool openSd(const std::string& dir)
    {
        static const char* names[LAYERS] = { "earth.002", "surface.002", "building.002", "buildx.002", "buildy.002" };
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
#ifdef ESP_PLATFORM
    esp_partition_mmap_handle_t mmap_handle_ = 0;
    bool mapped_ = false;
#endif
};
