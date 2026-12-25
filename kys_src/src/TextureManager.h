#pragma once
#include "Engine.h"
#include "ZipFile2.h"
#include <map>
#include <unordered_map>
#include <vector>

//图片纹理类，用字串和编号来索引
//一个纹理最多可以包含10张子纹理，会随机被贴出，模拟动态效果
//每组图片的偏移用两个int16[n][2]来保存，需要注意的是，UI元素使用的图片最好其偏移都设为0，否则计算鼠标范围时会有一些问题，使用起来也比较麻烦

struct GroupInfo
{
    ZipFile2 zip;
    std::string path;
    std::string ext_ = ".png";
};

struct TextureWarpper
{
    enum
    {
        SUB_TEXTURE_COUNT = 10,
    };

    Texture* tex[SUB_TEXTURE_COUNT] = { nullptr };
    Texture* tex_white = nullptr;
    int w = 0, h = 0, dx = 0, dy = 0;
    bool loaded = false;
    int count = 1;
    int prev_show;
    uint32_t last_use = 0;       // adv_kys: LRU stamp for eviction
    bool pinned = false;         // adv_kys: PAL-style preloaded scene tile (never evicted)
    void setTex(Texture* t);
    Texture* getTexture(int i = 0) { return tex[i]; }

    GroupInfo* group_info_ = nullptr;
    int num_ = -1;
    void* node_ = nullptr;         // owning TextureGroup (for eviction)

    void load();
    void unload();
    void createWhiteTexture();

private:
    void destory();
};

struct TextureGroup
{
    friend class TextureManager;

public:
    // adv_kys: no per-group index arrays (the 4129-entry smap group cost 33 KB
    // of pointers/offsets). Wrappers are created on demand in a hash map and
    // the dx/dy offsets are read from index.ka/index.txt on first use.
    std::unordered_map<int, TextureWarpper*> wrappers_;
    // adv_kys: direct slot array for the scene-level preload path (no hash).
    // Only filled for the few hundred tiles a scene actually uses.
    std::vector<TextureWarpper*> slots_;
    // adv_kys: when the packed key/offset table (index.ktab, 6 B/entry:
    // id<<32 | dx<<16 | dy) is available for this group it replaces the
    // per-tile index.ka open/fseek/read (SD calls dominate tile load time).
    std::vector<uint8_t> ktab_;
    int ktab_done_ = 0;
    int count_ = 0;
    int index_kind_ = 0;                 // 0 none, 1 index.ka, 2 index.txt (read on demand from SD)
    int inited_ = 0;
    GroupInfo info_;
    // adv_kys: small page cache over index.ka so per-wrapper offset lookups
    // don't reopen/fseek the file on SD every time.
    mutable uint32_t ka_page_base_ = 0xFFFFFFFFu;   // entry index of page start
    mutable int16_t ka_page_[256 * 2];              // 256 (dx,dy) pairs = 1 KB
    TextureWarpper* getWrapper(int idx);
    void evictFor(int keep_num, uint32_t need_bytes, uint32_t need_largest = 0);
    // adv_kys: PAL-style scene pinning - preload a list of texture ids into
    // memory once (no eviction, no SD reads per frame) and unpin on scene exit.
    int pinList(const std::vector<int>& nums);
    void unpinAll();
    int pinnedCount() const;
    // adv_kys: compact pinned table (sorted by id): no wrapper/hash overhead
    std::vector<std::pair<int, Texture*>> pinned_;
    Texture* pinnedFind(int idx) const;
    std::string getFileContent(const std::string& filename);
    int getTextureCount() const { return count_; }
    void readOffset(int idx, int& dx, int& dy) const;

protected:
    void init(const std::string& path, int load_from_path, int load_all);
};

struct TextureRenderInfo
{
    Color c = { 255, 255, 255, 255 };
    uint8_t alpha = 255;
    double zoom_x = 1;
    double zoom_y = 1;
    double angle = 0;
    uint8_t white = 0;
    std::vector<Color> color_v;
    std::vector<float> brightness_v;
};

class TextureManager
{
private:
    TextureManager();
    virtual ~TextureManager();
    std::string path_;
    int load_from_path_ = 0;    //0 - 先尝试读取zip，如没有则读取目录；1 - 不尝试读取zip，直接读取目录
    int load_all_ = 0;
    std::map<const std::string, TextureGroup> map_;

public:
    using RenderInfo = TextureRenderInfo;

public:
    static TextureManager* getInstance()
    {
        static TextureManager tm;
        return &tm;
    }

public:
    void renderTexture(TextureWarpper* tex, int x, int y, const RenderInfo& info = {}, int w = -1, int h = -1);
    void renderTextureDirect(TextureWarpper* tex, int x, int y, const RenderInfo& info = {}, int w = -1, int h = -1) { renderTextureImpl(tex, x, y, info, w, h); }
private:
    void renderTextureImpl(TextureWarpper* tex, int x, int y, const RenderInfo& info, int w, int h);
public:
    void renderTexture(const std::string& path, int num, int x, int y, const RenderInfo& info = {}, int w = -1, int h = -1);
    // adv_kys: fast path for a "smap" tile at logical (x, y) with identity colour
    void renderSmapTile(int num, int x, int y);
    // adv_kys: 大地图 tile from the flash data partition (MainMapData pack) -
    // zero-RAM stack KyTexture blit (same idea as renderSmapTile).
    void renderMmapTile(int num, int x, int y, bool light);
    void mmapTileSize(int num, int& w, int& h, int& dy);

    TextureWarpper* getTexture(const std::string& path, int num);
    int getTextureGroupCount(const std::string& path);
    TextureGroup* getTextureGroup(const std::string& path);
    int pinTextures(const std::string& path, const std::vector<int>& nums);
    void unpinTextures(const std::string& path);
    void setLoadFromPath(int l) { load_from_path_ = l; }
    void setLoadAll(int l) { load_all_ = l; }
    void unloadGroup(const std::string& path);
};
