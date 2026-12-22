#include "TextureManager.h"
#include "GameUtil.h"
#include "RunNode.h"
#include "UIRenderer.h"
#include "filefunc.h"
#include "strfunc.h"
static uint32_t g_use_stamp = 100;
#include <cstdio>
#include <dirent.h>
#include "sdl3_internal.h"
static std::string g_smap_dir;   // adv_kys: original DOS submap tile packs (smap<slot>)
void TextureManagerSetSmapDir(const std::string& d) { g_smap_dir = d; }
static inline std::string resolveGroup(const std::string& path)
{
    if (!g_smap_dir.empty() && path == "smap") { return g_smap_dir; }
    return path;
}
#include <string>
#include <algorithm>
struct TextureGroup;
extern "C" uint32_t kys_heap_free(void);
extern "C" uint32_t kys_heap_largest(void);


void TextureWarpper::setTex(Texture* t)
{
    destory();
    tex[0] = t;
    count = 1;
    loaded = true;
    Engine::getInstance()->getTextureSize(t, w, h);
}

static uint32_t g_tex_load_stamp = 0;

void TextureWarpper::load()
{
    if (!loaded)
    {
        // adv_kys: keep a reserve for the frame loop; evict older textures of
        // this group before the allocator runs dry.
        if (node_ && !pinned)
        {
            uint32_t f = kys_heap_free(), l = kys_heap_largest();
            if (l < 4500u || f < 11000u)
            {
                static_cast<TextureGroup*>(node_)->evictFor(num_, 18000u, 6000u);
            }
        }
        loaded = true;
        if (group_info_->zip.opened())
        {
            tex[0] = Engine::getInstance()->loadImageFromMemory(group_info_->zip.readFile(std::to_string(num_) + group_info_->ext_));
        }
        else
        {
            tex[0] = Engine::getInstance()->loadImage(group_info_->path + "/" + std::to_string(num_) + group_info_->ext_);
        }
        if (tex[0])
        {
            count = 1;
        }
        else
        {
            for (int i = 0; i < TextureWarpper::SUB_TEXTURE_COUNT; i++)
            {
                if (group_info_->zip.opened())
                {
                    tex[i] = Engine::getInstance()->loadImageFromMemory(group_info_->zip.readFile(std::to_string(num_) + "_" + std::to_string(i) + group_info_->ext_));
                }
                else
                {
                    tex[i] = Engine::getInstance()->loadImage(group_info_->path + "/" + std::to_string(num_) + "_" + std::to_string(i) + group_info_->ext_);
                }
                if (tex[i] == nullptr)
                {
                    count = i;
                    break;
                }
            }
        }
        Engine::getInstance()->getTextureSize(tex[0], w, h);
        for (auto t : tex)
        {
            Engine::getInstance()->setTextureAlphaMod(t, BLENDMODE_BLEND);
        }
        last_use = ++g_tex_load_stamp;
    }
}

void TextureWarpper::createWhiteTexture()
{
    if (tex_white == nullptr)
    {
        if (group_info_->zip.opened())
        {
            tex_white = Engine::getInstance()->loadImageFromMemory(group_info_->zip.readFile(std::to_string(num_) + group_info_->ext_), 1);
        }
        else
        {
            tex_white = Engine::getInstance()->loadImage(group_info_->path + "/" + std::to_string(num_) + group_info_->ext_, 1);
        }
    }
}

void TextureWarpper::unload()
{
    for (int i = 0; i < SUB_TEXTURE_COUNT; i++)
    {
        if (tex[i]) { Engine::destroyTexture(tex[i]); tex[i] = nullptr; }
    }
    if (tex_white) { Engine::destroyTexture(tex_white); tex_white = nullptr; }
    loaded = false;
    w = h = 0;
}

void TextureWarpper::destory()
{
    for (int i = 0; i < SUB_TEXTURE_COUNT; i++)
    {
        if (tex[i])
        {
            Engine::destroyTexture(tex[i]);
        }
    }
}

std::string TextureGroup::getFileContent(const std::string& filename)
{
    if (!inited_)
    {
        return "";
    }
    if (info_.zip.opened())
    {
        return info_.zip.readFile(filename);
    }
    else
    {
        return filefunc::readFileToString(info_.path + "/" + filename);
    }
}

void TextureGroup::init(const std::string& path, int load_from_path, int load_all)
{
    //纹理组信息
    if (!inited_)
    {
        inited_ = 1;
        ka_page_base_ = 0xFFFFFFFFu;
        info_.path = path;
        if (!load_from_path)
        {
            info_.zip.openRead(path + ".zip");
        }

        // adv_kys: for directory groups with an index.ka file, derive the
        // texture count from the index size instead of listing the directory
        // (smap has 3600+ files; listing them would need hundreds of KB).
        bool fast_count = false;
        {
            std::FILE* kf = nullptr;
            if (!info_.zip.opened())
            {
                std::string ka = info_.path + "/index.ka";
                kf = std::fopen(ka.c_str(), "rb");
            }
            if (kf)
            {
                std::fseek(kf, 0, SEEK_END);
                long sz = std::ftell(kf);
                std::fclose(kf);
                if (sz > 0)
                {
                    fast_count = true;
                    count_ = (int)(sz / 4);
                    if (filefunc::fileExist(info_.path + "/0.png")) { info_.ext_ = ".png"; }
                    else if (filefunc::fileExist(info_.path + "/0.webp")) { info_.ext_ = ".webp"; }
                }
            }
        }
        if (!fast_count)
        {
            // adv_kys: scan the directory with readdir directly (no
            // vector<string> of every file name - that growth was
            // OOM-triggering at low heap for the 116-entry head group).
#ifdef ESP_PLATFORM
            {
                DIR* dir = opendir(info_.path.c_str());
                int max_num = -1;
                std::string image_ext;
                if (dir)
                {
                    struct dirent* de;
                    while ((de = readdir(dir)) != nullptr)
                    {
                        std::string name = de->d_name;
                        if (name == "." || name == "..") { continue; }
                        std::string ext = strfunc::toLowerCase(filefunc::getFileExt(name));
                        if (ext != "png" && ext != "webp") { continue; }
                        if (image_ext.empty()) { image_ext = ext; }
                        else if (image_ext != ext) { closedir(dir); LOG("Texture group {} mixes PNG and WebP files; use one image format per group\n", info_.path); return; }
                        std::string main_name = filefunc::getFileMainNameWithoutPath(name);
                        auto nums = strfunc::findNumbers<int>(main_name);
                        if (!nums.empty()) { max_num = (std::max)(max_num, nums[0]); }
                    }
                    closedir(dir);
                }
                if (!image_ext.empty()) { info_.ext_ = "." + image_ext; }
                count_ = (std::max)(0, max_num + 1);
            }
#else
            std::vector<std::string> files;
            if (info_.zip.opened())
            {
                files = info_.zip.getFileNames();
            }
            else
            {
                files = filefunc::getFilesInPath(info_.path);
            }

            int max_num = -1;
            std::string image_ext;
            bool mixed_image_formats = false;
            for (auto& f : files)
            {
                auto ext = strfunc::toLowerCase(filefunc::getFileExt(f));
                if (ext != "png" && ext != "webp")
                {
                    continue;
                }
                if (image_ext.empty())
                {
                    image_ext = ext;
                }
                else if (image_ext != ext)
                {
                    mixed_image_formats = true;
                    break;
                }
                auto name = filefunc::getFileMainNameWithoutPath(f);
                auto nums = strfunc::findNumbers<int>(name);
                if (!nums.empty())
                {
                    max_num = (std::max)(max_num, nums[0]);
                }
            }
            if (mixed_image_formats)
            {
                LOG("Texture group {} mixes PNG and WebP files; use one image format per group\n", info_.path);
                return;
            }
            if (!image_ext.empty())
            {
                info_.ext_ = "." + image_ext;
                files.clear(); files.shrink_to_fit();
            }
            count_ = (std::max)(0, max_num + 1);
#endif
        }
        {
            if (info_.zip.opened())
            {
                std::string itxt = info_.zip.readFile("index.txt");
                std::string ika = info_.zip.readFile("index.ka");
                index_kind_ = !ika.empty() ? 1 : (!itxt.empty() ? 2 : 0);
            }
            else
            {
                if (filefunc::fileExist(info_.path + "/index.ka")) { index_kind_ = 1; }
                else if (filefunc::fileExist(info_.path + "/index.txt")) { index_kind_ = 2; }
                else { index_kind_ = 0; }
            }
        }
#ifdef ESP_PLATFORM
        // adv_kys: load the packed index table once (2 B * count) so tile
        // offset lookups need no SD access at all.
        if (!info_.zip.opened() && index_kind_ == 1 && !ktab_done_)
        {
            ktab_done_ = 1;
            std::string kp = info_.path + "/index.ktab";
            std::FILE* kf = std::fopen(kp.c_str(), "rb");
            if (kf)
            {
                std::fseek(kf, 0, SEEK_END);
                long ksz = std::ftell(kf);
                std::fseek(kf, 0, SEEK_SET);
                if (ksz > 8 && ksz < 200000)
                {
                    ktab_.resize((size_t)ksz);
                    if (std::fread(ktab_.data(), 1, (size_t)ksz, kf) != (size_t)ksz) ktab_.clear();
                }
                std::fclose(kf);
            }
        }
#endif
        if (info_.zip.opened())
        {
            LOG("Load texture group from file: {}.zip, {} textures\n", info_.path, count_);
        }
        else
        {
            LOG("Load texture group from path: {}, {} textures\n", info_.path, count_);
        }
    }
    if (load_all)
    {
        for (int i = 0; i < count_; i++)
        {
            auto w = getWrapper(i);
            if (w) { w->load(); }
        }
    }
}

TextureManager::TextureManager()
{
    path_ = GameUtil::PATH() + "resource/";
}

void TextureManager::unloadGroup(const std::string& path)
{
    std::string gpath = resolveGroup(path);
    auto it = getInstance()->map_.find(gpath);
    if (it == getInstance()->map_.end()) return;
    auto& g = it->second;
    for (auto& kv : g.wrappers_)
    {
        auto* w = kv.second;
        if (w) { w->unload(); w->~TextureWarpper(); std::free(w); }
    }
    g.wrappers_.clear();
    // adv_kys: keep count_/index_kind_/ext so a group without index.ka doesn't
    // have to re-list the directory (vector<string> growth) when reloaded.
    g.ka_page_base_ = 0xFFFFFFFFu;
}

TextureManager::~TextureManager()
{
    for (auto& m : map_)
    {
        for (auto& kv : m.second.wrappers_)
        {
            kv.second->~TextureWarpper(); std::free(kv.second);
        }
    }
}

#ifdef ESP_PLATFORM
// adv_kys: one-open KYSIMG2 tile loader for the scene preload (SD VFS calls
// are slow: fopen+fread+fseek+close per tile, with the 18-byte header read
// from the same buffer, no stdio round trips).
static Texture* loadImg2Fast(const std::string& fn)
{
    // adv_kys: KYSIMG2 tile loader for the scene preload. The heap on the
    // PSRAM-less S3 is fragmented into 4-8 KB blocks by the time the scene
    // preload runs, so read the tile in 2 KB chunks with ONE fopen/fclose
    // (2 KB buffer) and decode straight into the palette-indexed pixel block.
    extern int g_img_pw, g_img_ph, g_img2_has_a;
    extern void* g_img2_rgb;
    extern void* g_img2_a;
    std::FILE* f = std::fopen(fn.c_str(), "rb");
    if (!f) return nullptr;
    enum { kChunk = 2048 };
    uint8_t chunk[kChunk];
    uint8_t hdr[18];
    if (std::fread(hdr, 1, 18, f) != 18 || std::memcmp(hdr, "KYSIMG2\0", 8) != 0) { std::fclose(f); return nullptr; }
    int lw = hdr[8] | (hdr[9] << 8), lh = hdr[10] | (hdr[11] << 8);
    int pw = hdr[12] | (hdr[13] << 8), ph = hdr[14] | (hdr[15] << 8);
    int has_a = hdr[16];
    if (lw <= 0 || lh <= 0 || pw <= 0 || ph <= 0) { std::fclose(f); return nullptr; }
    size_t n = (size_t)pw * ph, asz = has_a ? (n + 7) / 8 : 0;
    uint8_t* rgb = (uint8_t*)std::malloc(n + asz);
    if (!rgb) { std::fclose(f); return nullptr; }
    uint8_t* a = has_a ? rgb + n : nullptr;
    // RGB565 payload: 2 bytes per pixel, chunked
    size_t done = 0;
    while (done < n)
    {
        size_t cnt = n - done; if (cnt > kChunk / 2) cnt = kChunk / 2;
        if (std::fread(chunk, 2, cnt, f) != cnt) { std::fclose(f); std::free(rgb); return nullptr; }
        for (size_t i = 0; i < cnt; i++)
        {
            uint16_t c = (uint16_t)(chunk[i * 2] | (chunk[i * 2 + 1] << 8));
            int rr = ((c >> 11) & 31) * 255 / 31, gg = ((c >> 5) & 63) * 255 / 63, bb = (c & 31) * 255 / 31;
            rgb[done + i] = rgb565(rr, gg, bb);
        }
        done += cnt;
    }
    if (has_a)
    {
        std::memset(a, 0, asz);
        size_t d2 = 0;
        while (d2 < n)
        {
            size_t cnt = n - d2; if (cnt > kChunk) cnt = kChunk;
            if (std::fread(chunk, 1, cnt, f) != cnt) { std::fclose(f); std::free(rgb); return nullptr; }
            for (size_t i = 0; i < cnt; i++) if (chunk[i] >= 128) a[(d2 + i) >> 3] |= (uint8_t)(1u << ((d2 + i) & 7));
            d2 += cnt;
        }
    }
    std::fclose(f);
    SDL_Surface* s = new SDL_Surface();
    std::memset(s, 0, sizeof(SDL_Surface));
    s->format = SDL_PIXELFORMAT_RGBA8888; s->refcount = 1;
    s->w = lw; s->h = lh; s->pitch = 0; s->pixels = nullptr;
    g_img2_rgb = rgb; g_img2_a = a; g_img2_has_a = has_a;
    g_img_pw = pw; g_img_ph = ph;
    Texture* t = SDL_CreateTextureFromSurface(nullptr, s);
    SDL_DestroySurface(s);
    return t;
}
#endif

Texture* TextureGroup::pinnedFind(int idx) const
{
    size_t lo = 0, hi = pinned_.size();
    while (lo < hi)
    {
        size_t mid = (lo + hi) / 2;
        if (pinned_[mid].first == idx) return pinned_[mid].second;
        if (pinned_[mid].first < idx) lo = mid + 1; else hi = mid;
    }
    return nullptr;
}

int TextureGroup::pinList(const std::vector<int>& nums)
{
    // adv_kys: PAL-style preload. Decode each used tile once, store a bare
    // Texture* in a sorted table AND give it a wrapper in the slot array
    // (dx/dy from index.ka) so the render loop needs no hash lookups at all
    // and never evicts/reloads these tiles.
    int n = 0;
    int fails = 0;
    if ((int)slots_.size() < count_) slots_.resize((size_t)count_, nullptr);
    for (int id : nums)
    {
        if (id < 0 || id >= count_) continue;
        if (pinnedFind(id)) { n++; continue; }
        std::string fn = info_.path + "/" + std::to_string(id) + info_.ext_;
        // adv_kys: keep a hard floor for the frame loop + UI; the preload
        // stops once free heap gets low (heap_free is optimistic, largest is
        // what matters for the loader's buffers).
        // stop when the heap can no longer take another tile (keep ~12 KB for
        // the frame loop + UI); an OOM inside the preload is not fatal, just
        // skip the tile and try the next one.
        if (kys_heap_free() < 17000u) break;
        if (kys_heap_largest() < 8000u) break;
        Texture* t = loadImg2Fast(fn);
        if (!t) { if (++fails >= 6) break; continue; }
        pinned_.emplace_back(id, t);

        // wrapper for dx/dy, owned in wrappers_ (freed by the destructor or
        // eviction path); mark it so evictFor never unloads/modifies it.
        TextureWarpper* w = getWrapper(id);
        if (w)
        {
            w->pinned = true;
            w->tex[0] = t; w->count = 1; w->loaded = true;
            slots_[id] = w;
        }
        n++;
    }
    return n;
}

void TextureGroup::unpinAll()
{
    for (auto& kv : pinned_)
    {
        if (kv.second) Engine::destroyTexture(kv.second);
    }
    pinned_.clear();
    pinned_.shrink_to_fit();
    // clear the slot array without freeing any wrapper (inner wrappers live
    // in wrappers_ and are freed there; pinned wrappers are dropped by the
    // pinned_ loop above when that path owns them).
    slots_.clear();
    slots_.shrink_to_fit();
}

int TextureGroup::pinnedCount() const
{
    return (int)pinned_.size();
}

#ifdef ESP_PLATFORM
// adv_kys: packed index.ktab for a texture group: the 4-byte (dx,dy) index.ka
// entries compressed to 2 bytes each (dx:1, dy:1 where the original values fit
// in -128..127; a 4-byte raw fallback record is used otherwise). Loaded into
// RAM once (2 B * count), replacing the per-tile index.ka open/fseek/read on
// SD (one SD call per tile load).
// File: [count:4] [has_mask:4] [mask bytes: (count+7)/8] [dx byte per bit=1]
//       [dy byte per bit=1]  (raw fallback not needed: index.ka offsets fit)
static bool ktab_lookup(const uint8_t* tab, size_t len, int id, int& dx, int& dy, bool& has)
{
    if (len < 8) { has = false; return false; }
    uint32_t count = (uint32_t)tab[0] | ((uint32_t)tab[1] << 8) | ((uint32_t)tab[2] << 16) | ((uint32_t)tab[3] << 24);
    if (id < 0 || (uint32_t)id >= count) { has = false; return false; }
    size_t msz = ((size_t)count + 7) / 8;
    if (len < 8 + msz) { has = false; return false; }
    const uint8_t* mask = tab + 8;
    size_t bit_off = 0;
    // count bits set before id
    uint32_t full = (uint32_t)id / 8;
    for (uint32_t i = 0; i < full; i++) bit_off += (size_t)__builtin_popcount((unsigned)mask[i]);
    uint8_t m = mask[full];
    uint32_t rem = (uint32_t)id % 8;
    bit_off += (size_t)__builtin_popcount((unsigned)(m & ((1u << rem) - 1u)));
    bool present = (m >> rem) & 1u;
    has = present;
    if (!present) return false;
    const uint8_t* dxp = tab + 8 + msz;
    const uint8_t* dyp = dxp + (len - 8 - msz) / 2;
    dx = (int8_t)dxp[bit_off];
    dy = (int8_t)dyp[bit_off];
    return true;
}
#endif

TextureWarpper* TextureGroup::getWrapper(int idx)
{
    if (idx < 0 || idx >= count_) return nullptr;
    if (idx < (int)slots_.size() && slots_[idx]) return slots_[idx];
    auto it = wrappers_.find(idx);
    if (it != wrappers_.end()) return it->second;
    // adv_kys: stay in the generic heap so a freed wrapper never strands a
    // dedicated heap_caps block (largest-free-block starvation).
    auto* w = (TextureWarpper*)std::malloc(sizeof(TextureWarpper));
    if (!w) return nullptr;
    new (w) TextureWarpper();
    int dx = 0, dy = 0;
    readOffset(idx, dx, dy);   // uses ktab_ (RAM) when present, else SD index.ka
    w->dx = dx;
    w->dy = dy;
    w->group_info_ = &info_;
    w->num_ = idx;
    w->node_ = this;
    wrappers_[idx] = w;
    return w;
}

void TextureGroup::readOffset(int idx, int& dx, int& dy) const
{
    dx = dy = 0;
    if (index_kind_ == 0) return;
    if (info_.zip.opened())
    {
        // dev/zip mode: read the index from the zip archive
        std::string index_ka = info_.zip.readFile("index.ka");
        if (!index_ka.empty())
        {
            size_t off = (size_t)idx * 4;
            if (off + 4 <= index_ka.size())
            {
                dx = (int16_t)((uint8_t)index_ka[off] | ((uint8_t)index_ka[off + 1] << 8));
                dy = (int16_t)((uint8_t)index_ka[off + 2] | ((uint8_t)index_ka[off + 3] << 8));
            }
            return;
        }
        std::string it = info_.zip.readFile("index.txt");
        std::string line;
        for (size_t p = 0; p < it.size(); )
        {
            size_t e = it.find('\n', p); if (e == std::string::npos) e = it.size();
            line.assign(it, p, e - p); p = e + 1;
            auto nums = strfunc::findNumbers<int>(line);
            if (nums.size() >= 3 && nums[0] == idx) { dx = nums[1]; dy = nums[2]; return; }
        }
        return;
    }
    if (index_kind_ == 1)
    {
#ifdef ESP_PLATFORM
        if (!ktab_.empty())
        {
            bool has = false;
            ktab_lookup(ktab_.data(), ktab_.size(), idx, dx, dy, has);
            if (has) return;
        }
#endif
        uint32_t base = (uint32_t)idx & ~255u;
        if (ka_page_base_ != base)
        {
            uint8_t buf[256 * 4];
            std::FILE* f = std::fopen((info_.path + "/index.ka").c_str(), "rb");
            if (!f) return;
            size_t got = 0;
            if (std::fseek(f, (long)base * 4, SEEK_SET) == 0) got = std::fread(buf, 1, sizeof(buf), f);
            std::fclose(f);
            for (size_t i = 0; i + 4 <= got; i += 4)
            {
                ka_page_[(i / 4) * 2] = (int16_t)(buf[i] | (buf[i + 1] << 8));
                ka_page_[(i / 4) * 2 + 1] = (int16_t)(buf[i + 2] | (buf[i + 3] << 8));
            }
            ka_page_base_ = got >= 4 ? base : 0xFFFFFFFFu;
            if (ka_page_base_ == 0xFFFFFFFFu) return;
        }
        uint32_t off = (uint32_t)idx - base;
        if (off < 256) { dx = ka_page_[off * 2]; dy = ka_page_[off * 2 + 1]; }
        return;
    }
    // index.txt: small text file
    std::FILE* f = std::fopen((info_.path + "/index.txt").c_str(), "rb");
    if (!f) return;
    char buf[256];
    while (std::fgets(buf, sizeof(buf), f))
    {
        auto nums = strfunc::findNumbers<int>(std::string(buf));
        if (nums.size() >= 3 && nums[0] == idx)
        {
            dx = nums[1];
            dy = nums[2];
            break;
        }
    }
    std::fclose(f);
}

static uint32_t g_evict_stamp = 0;
static int g_evict_count = 0;

void TextureGroup::evictFor(int keep_num, uint32_t need_bytes, uint32_t need_largest)
{
    int guard = 0;
    for (int i = 0; i < (int)wrappers_.size(); i++) {}
    uint32_t prev_f = kys_heap_free(), prev_l = kys_heap_largest();
    while ((kys_heap_free() < need_bytes || kys_heap_largest() < need_largest) && guard++ < 60)
    {
        if (guard > 3 && kys_heap_free() == prev_f && kys_heap_largest() == prev_l) break;   // no progress -> stop
        prev_f = kys_heap_free(); prev_l = kys_heap_largest();

        int num_copy = -1;
        TextureWarpper* victim = nullptr;
        for (auto& kv : wrappers_)
        {
            TextureWarpper* w = kv.second;
            if (!w || !w->loaded || w->num_ == keep_num || w->pinned) continue;
        // adv_kys: never evict the preloaded scene tiles (slots_ array), they
        // must stay resident for the whole sub-scene.
        if (w->num_ >= 0 && w->num_ < (int)slots_.size() && slots_[w->num_] == w) continue;
            if (!victim || w->last_use < victim->last_use) { victim = w; num_copy = w->num_; }
        }
        if (!victim || victim->last_use == 0) break;
        victim->unload();
        // keep the wrapper but drop it from the load map so its 88B struct +
        // hash node are reclaimed too; dx/dy are re-read cheaply on reload.
        wrappers_.erase(victim->num_);
        victim->~TextureWarpper();
        std::free(victim);
        ++g_evict_stamp;

    }
}

TextureWarpper* TextureManager::getTexture(const std::string& path, int num)
{
#ifdef ESP_PLATFORM
    if (path == "smap")
    {
        // adv_kys fast path: direct array lookup, no string/hash per tile.
        TextureGroup* g = getTextureGroup("smap");
        if (!g || g->count_ <= 0) return nullptr;
        return g->getWrapper(num);
    }
#endif
    std::string gpath = resolveGroup(path);
    auto p = path_ + gpath;
    auto& v = getInstance()->map_[gpath];
    //纹理组信息
    if (getTextureGroupCount(path) == 0)
    {
        return nullptr;
    }
    //纹理信息
    return v.getWrapper(num);
}

int TextureManager::getTextureGroupCount(const std::string& path)
{
    std::string gpath = resolveGroup(path);
#ifdef ESP_PLATFORM
    if (path == "smap")
    {
        static TextureGroup* s_smap = nullptr;
        if (!s_smap) s_smap = &getInstance()->map_[gpath];
        if (!s_smap->inited_)
        {
            s_smap->init(path_ + "/" + gpath, load_from_path_, load_all_);
        }
        return s_smap;
    }
#endif
    auto& v = getInstance()->map_[gpath];
    if (!v.inited_)
    {
        v.init(path_ + "/" + gpath, load_from_path_, load_all_);
    }
    return v.count_;
}

TextureGroup* TextureManager::getTextureGroup(const std::string& path)
{
    std::string gpath = resolveGroup(path);
#ifdef ESP_PLATFORM
    // adv_kys: cache the resolved smap group so the hot path does not
    // construct a std::string + hash lookup on every tile.
    static std::string s_cached_key; static TextureGroup* s_cached_g = nullptr;
    if (path == "smap" && s_cached_g && s_cached_key == gpath) return s_cached_g;
#endif
    auto& v = getInstance()->map_[gpath];
#ifdef ESP_PLATFORM
    if (path == "smap" && v.inited_) { s_cached_key = gpath; s_cached_g = &v; }
#endif
    if (!v.inited_)
    {
        v.init(path_ + "/" + gpath, load_from_path_, load_all_);
    }
    return &v;
}

int TextureManager::pinTextures(const std::string& path, const std::vector<int>& nums)
{
    TextureGroup* g = getTextureGroup(path);
    if (!g || g->count_ <= 0) return 0;
    return g->pinList(nums);
}

void TextureManager::unpinTextures(const std::string& path)
{
    std::string gpath = resolveGroup(path);
    auto it = getInstance()->map_.find(gpath);
    if (it != getInstance()->map_.end()) it->second.unpinAll();
}

void TextureManager::renderTexture(TextureWarpper* tex, int x, int y, const RenderInfo& info, int w, int h)
{
    if (tex == nullptr) { return; }
#ifndef ESP_PLATFORM
    auto engine = Engine::getInstance();
    if (!UIRenderer::getInstance()->isExecuting()
        && engine->getRenderTarget() == engine->getMainTexture())
    {
        UIRenderer::getInstance()->drawTexture(tex, x, y, info, w, h);
        return;
    }
#endif
    renderTextureImpl(tex, x, y, info, w, h);
}

void TextureManager::renderTextureImpl(TextureWarpper* tex, int x, int y, const RenderInfo& info, int w, int h)
{
    if (tex == nullptr) { return; }
    auto engine = Engine::getInstance();
    tex->last_use = ++g_use_stamp;
#ifdef ESP_PLATFORM
    // adv_kys: pinned (preloaded scene) tile -> direct blit, no load/evict
    if (tex->node_)
    {
        Texture* pt = static_cast<TextureGroup*>(tex->node_)->pinnedFind(tex->num_);
        if (pt)
        {
            extern int g_scene_zoom2;
            const float z2 = g_scene_zoom2 ? (float)g_scene_zoom2 : 1.0f;
            int rw2 = w, rh2 = h;
            float tw = 0, th = 0; SDL_GetTextureSize(pt, &tw, &th);
            // adv_kys: world tiles/layers are pre-scaled in the KYSIMG2 payload
            // (smap 0.75, everything else 0.1875), so render them 1:1 in pixel
            // space: logical size = physical px / g_scale. z2 is kept as an
            // informational multiplier (4 = 0.75 world framing).
            extern float g_scale;
            if (rw2 < 0) rw2 = int(tw * info.zoom_x / g_scale);
            if (rh2 < 0) rh2 = int(th * info.zoom_y / g_scale);
            (void)z2;
            engine->setColor(pt, { info.c.r, info.c.g, info.c.b, info.alpha });
            engine->renderTexture(pt, x - tex->dx, y - tex->dy, rw2, rh2, info.angle);
            return;
        }
    }
#endif
    tex->load();
    if (tex->tex[0] == nullptr)
    {
        // adv_kys: heap exhausted -> evict old textures from this group and retry once
        if (tex->node_ && !tex->pinned) { static_cast<TextureGroup*>(tex->node_)->evictFor(tex->num_, 16000, 6000); }
        if (!tex->loaded) tex->load();
        if (tex->tex[0] == nullptr) { return; }
    }
    int rw = w;
    int rh = h;
#ifdef ESP_PLATFORM
    extern int g_scene_zoom2;
    const float z2 = g_scene_zoom2 ? (float)g_scene_zoom2 : 1.0f;
#else
    const float z2 = 1.0f;
#endif
    if (rw < 0)
    {
        rw = int(tex->w * info.zoom_x * z2);
    }
    if (rh < 0)
    {
        rh = int(tex->h * info.zoom_y * z2);
    }
#ifdef ESP_PLATFORM
    if (tex->tex[0])
    {
        // adv_kys: pre-scaled KYSIMG2 payloads are rendered 1:1 in pixel space
        // (the texture's logical w/h is the original art size, its pixel size
        // is already downscaled). w/h < 0 means "use the natural size".
        extern float g_scale;
        KyTexture* kt = (KyTexture*)tex->tex[0];
        if (w < 0) { rw = int(kt->pw * info.zoom_x / g_scale); }
        if (h < 0) { rh = int(kt->ph * info.zoom_y / g_scale); }
    }
#endif
    size_t i = 0;
    if (tex->count > 1)
    {
        int now = RunNode::getShowTimes();
        //此处同时模拟随机的水面和大场景的瀑布
        if (now == tex->prev_show)
        {
            //若本张图在一帧中再次出现则更换一个贴图
            i = rand() % tex->count;
        }
        else
        {
            //若本张图在一帧中首次出现则顺序贴图
            i = now % tex->count;
        }
        tex->prev_show = now;
    }

    Color c = info.c;
    c.a = info.alpha;
    Rect r = { x, y, rw, rh };
    if (info.color_v.empty() && info.brightness_v.empty())
    {
        engine->setColor(tex->tex[i], c);
        engine->renderTexture(tex->tex[i], r.x - tex->dx, r.y - tex->dy, r.w, r.h, info.angle);
    }
    else
    {
        engine->setColor(tex->tex[i], { 255, 255, 255, info.alpha });
        Rect r1 = { r.x - tex->dx, r.y - tex->dy, rw, rh };
        engine->renderTextureLight(tex->tex[i], nullptr, &r1, info.color_v, info.brightness_v, info.angle);
    }
    if (info.white)
    {
        tex->createWhiteTexture();
        engine->setColor(tex->tex_white, { 255, 255, 255, info.white });
        engine->renderTexture(tex->tex_white, r.x - tex->dx, r.y - tex->dy, r.w, r.h, info.angle);
    }
}
