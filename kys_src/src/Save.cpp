#include "Save.h"
#include "kys_heap.h"
#include "WebStorage.h"
#include "SaveSlot.h"
#include "GameUtil.h"
#include "GrpIdxFile.h"
#include "NewSave.h"
#include "PotConv.h"
#include "ZipFile2.h"
#include "filefunc.h"
#include <filesystem>

Save::Save()
{
}

Save::~Save()
{
}

namespace
{
SaveSlot bundledSlot(int number) { return {GameUtil::PATH() + "save", number}; }
#ifdef __EMSCRIPTEN__
const std::string playerDirectory = "/persist/save";
#else
const std::string playerDirectory;
#endif

std::optional<std::filesystem::file_time_type> fileTime(const std::string& filename)
{
    std::error_code error;
    const std::filesystem::path path(std::u8string(filename.begin(), filename.end()));
    if (!std::filesystem::is_regular_file(path, error)) return {};
    auto modified = std::filesystem::last_write_time(path, error);
    if (error) return {};
    return modified;
}

auto resolveSlot(int number, bool zipEnabled)
{
    return findSaveSlot(bundledSlot(number), playerDirectory, zipEnabled, fileTime);
}
}

std::string Save::slotFilename(int number) const
{
    auto slot = resolveSlot(number, ZIP_SAVE);
    return slot ? slot->primaryFile() : std::string{};
}

void Save::updateAllPtrVector()
{
    toPtrVector(roles_mem_, roles_);
    toPtrVector(items_mem_, items_);
    toPtrVector(submap_infos_mem_, submap_infos_);
    toPtrVector(magics_mem_, magics_);
    toPtrVector(shops_mem_, shops_);
}

// adv_kys: 存档使用自定义二进制格式（文件名仍为 <目录>/<编号>.db），
// 图层/事件数据沿用 allsin.grp/alldef.grp（或 zip 内的 s1.grp/d1.grp）。
static const char kAdvSaveMagic[8] = { 'K','Y','S','A','D','V','0','1' };

// --- on-demand submap layer/event data (one shared cache slot) ---
// adv_kys: the six 64x64 int16 layers are stored palette-compressed (1 byte
// per cell + per-layer palette) instead of 49 KB of raw int16.
static MAP_INT* g_sm_layers = nullptr;      // [SUBMAP_LAYER_COUNT][COORD*COORD] decoded scratch (unused now)
static uint8_t* g_sm_cells[SUBMAP_LAYER_COUNT] = {};    // one 4 KB block per layer (allocated separately to avoid needing one big block)
static int16_t* g_sm_pal = nullptr;         // SUBMAP_LAYER_COUNT * 256 entries (unused slots = 0)
static uint16_t* g_sm_pal_n = nullptr;      // SUBMAP_LAYER_COUNT palette sizes
static const int kSmEvChunks = 4;
static const int kSmEvChunkN = (SUBMAP_EVENT_COUNT + kSmEvChunks - 1) / kSmEvChunks;
static SubMapEvent* g_sm_events_ch[kSmEvChunks] = {};
static int16_t g_sm_slot = -1;
static std::string g_layers_path, g_events_path;

MAP_INT*& SubMapInfo::cacheLayers() { return g_sm_layers; }
SubMapEvent*& SubMapInfo::cacheEvents() { return g_sm_events_ch[0]; }
SubMapEvent* SubMapInfo::eventPtr(int i)
{
    if (i < 0 || i >= SUBMAP_EVENT_COUNT) return nullptr;
    int c = i / kSmEvChunkN;
    if (!g_sm_events_ch[c]) return nullptr;
    return &g_sm_events_ch[c][i % kSmEvChunkN];
}
int16_t& SubMapInfo::cacheSlot() { return g_sm_slot; }

static const int kSmCells = SUBMAP_LAYER_COUNT * SUBMAP_COORD_COUNT * SUBMAP_COORD_COUNT;
static const int kSmCellsOne = SUBMAP_COORD_COUNT * SUBMAP_COORD_COUNT;

static bool loadSubMapSlot(int slot)
{
    if (slot < 0) return false;
    for (int layer = 0; layer < SUBMAP_LAYER_COUNT; layer++)
    {
        if (!g_sm_cells[layer]) g_sm_cells[layer] = (uint8_t*)std::malloc(kSmCellsOne);
        if (!g_sm_cells[layer]) { LOG("[kys] loadSubMapSlot: cells malloc failed layer {}\n", layer); return false; }
        std::memset(g_sm_cells[layer], 0, kSmCellsOne);
    }
    if (!g_sm_pal) g_sm_pal = (int16_t*)std::malloc(sizeof(int16_t) * SUBMAP_LAYER_COUNT * 256);
    if (!g_sm_pal_n) g_sm_pal_n = (uint16_t*)std::malloc(sizeof(uint16_t) * SUBMAP_LAYER_COUNT);
    if (!g_sm_pal || !g_sm_pal_n) { LOG("[kys] loadSubMapSlot: pal malloc failed\n"); return false; }
    std::memset(g_sm_pal_n, 0, sizeof(uint16_t) * SUBMAP_LAYER_COUNT);
    // events in small chunks (a 4.4 KB block doesn't fit in the largest hole)
    for (int c = 0; c < kSmEvChunks; c++)
    {
        if (!g_sm_events_ch[c]) g_sm_events_ch[c] = (SubMapEvent*)std::malloc(sizeof(SubMapEvent) * kSmEvChunkN);
        if (!g_sm_events_ch[c]) { LOG("[kys] loadSubMapSlot: events chunk {} failed\n", c); return false; }
        std::memset(g_sm_events_ch[c], 0, sizeof(SubMapEvent) * kSmEvChunkN);
    }

    bool ok = false;
    FILE* f = g_layers_path.empty() ? nullptr : std::fopen(g_layers_path.c_str(), "rb");
    if (f)
    {
        // read one layer in small chunks and palette-compress it on the fly
        enum { CH = 256 };
        MAP_INT chunk[CH];
        ok = true;
        for (int layer = 0; layer < SUBMAP_LAYER_COUNT && ok; layer++)
        {
            long off = (long)slot * (long)(sizeof(MAP_INT) * kSmCells) + (long)layer * (long)(sizeof(MAP_INT) * kSmCellsOne);
            std::fseek(f, off, SEEK_SET);
            int16_t* pal = g_sm_pal + layer * 256;
            int n = 0;
            uint8_t* dst = g_sm_cells[layer];
            for (int i = 0; i < kSmCellsOne && ok; )
            {
                int cnt = (kSmCellsOne - i < CH) ? (kSmCellsOne - i) : CH;
                if (std::fread(chunk, sizeof(MAP_INT), cnt, f) != (size_t)cnt) { ok = false; break; }
                for (int j = 0; j < cnt; j++)
                {
                    MAP_INT v = chunk[j];
                    int k = -1;
                    for (int p = 0; p < n; p++) { if (pal[p] == v) { k = p; break; } }
                    if (k < 0)
                    {
                        if (n < 256) { k = n; pal[n++] = v; }
                        else { k = 0; }
                    }
                    dst[i + j] = (uint8_t)k;
                }
                i += cnt;
            }
            g_sm_pal_n[layer] = (uint16_t)n;
        }
        std::fclose(f);
    }
    if (!ok) { for (int layer = 0; layer < SUBMAP_LAYER_COUNT; layer++) std::memset(g_sm_cells[layer], 0, kSmCellsOne); }
    ok = false;
    f = g_events_path.empty() ? nullptr : std::fopen(g_events_path.c_str(), "rb");
    if (f)
    {
        ok = true;
        for (int c = 0; c < kSmEvChunks && ok; c++)
        {
            long off = (long)slot * (long)(sizeof(SubMapEvent) * SUBMAP_EVENT_COUNT) + (long)c * (long)(sizeof(SubMapEvent) * kSmEvChunkN);
            std::fseek(f, off, SEEK_SET);
            if (std::fread(g_sm_events_ch[c], 1, sizeof(SubMapEvent) * kSmEvChunkN, f) == 0) ok = false;
        }
        std::fclose(f);
    }
    if (!ok) { for (int c = 0; c < kSmEvChunks; c++) std::memset(g_sm_events_ch[c], 0, sizeof(SubMapEvent) * kSmEvChunkN); }
    g_sm_slot = (int16_t)slot;
    return true;
}

void SubMapInfo::ensureLoaded()
{
    if (g_sm_slot == fileSlot_) return;
    loadSubMapSlot(fileSlot_);
}

MAP_INT SubMapInfo::layerValue(int layer, int x, int y)
{
    ensureLoaded();
    if (layer < 0 || layer >= SUBMAP_LAYER_COUNT || !g_sm_cells[layer]) return 0;
    int i = y * SUBMAP_COORD_COUNT + x;
    if (i < 0 || i >= kSmCellsOne) return 0;
    int k = g_sm_cells[layer][i];
    if (k >= g_sm_pal_n[layer]) return 0;
    return g_sm_pal[layer * 256 + k];
}

void SubMapInfo::setLayerValue(int layer, int x, int y, MAP_INT v)
{
    ensureLoaded();
    if (layer < 0 || layer >= SUBMAP_LAYER_COUNT || !g_sm_cells[layer]) return;
    int i = y * SUBMAP_COORD_COUNT + x;
    if (i < 0 || i >= kSmCellsOne) return;
    int16_t* pal = g_sm_pal + layer * 256;
    int n = g_sm_pal_n[layer];
    for (int j = 0; j < n; j++) { if (pal[j] == v) { g_sm_cells[layer][i] = (uint8_t)j; return; } }
    if (n < 256) { pal[n] = v; g_sm_pal_n[layer] = (uint16_t)(n + 1); g_sm_cells[layer][i] = (uint8_t)n; }
}
void Save::setSubMapDataFiles(const std::string& layers, const std::string& events)
{
    if (g_layers_path != layers || g_events_path != events)
    {
        g_layers_path = layers;
        g_events_path = events;
        g_sm_slot = -1;
    }
}


static void writeBinPOD(std::FILE* f, const void* p, size_t n) { std::fwrite(p, 1, n, f); }
static bool readBinPOD(std::FILE* f, void* p, size_t n) { return std::fread(p, 1, n, f) == n; }

static bool saveRToFile(const std::string& filename)
{
    std::FILE* f = std::fopen(filename.c_str(), "wb");
    if (!f) { return false; }
    auto* sv = Save::getInstance();
    writeBinPOD(f, kAdvSaveMagic, 8);
    std::vector<Save::BaseInfo> base = { *(Save::BaseInfo*)sv };
    NewSave::writeRecords(f, base);
    std::vector<ItemList> bag(sv->Items, sv->Items + ITEM_IN_BAG_COUNT);
    NewSave::writeRecords(f, bag);
    NewSave::writeRecords(f, sv->getRolesMem());
    NewSave::writeRecords(f, sv->getItemsMem());
    NewSave::writeRecords(f, sv->getSubMapInfosMem());
    NewSave::writeRecords(f, sv->getMagicsMem());
    NewSave::writeRecords(f, sv->getShopsMem());
    std::fclose(f);
    return true;
}

void Save::preload()
{
    // Reserve capacities, but keep the vectors in Save so setAllMem can steal the buffer.
    roles_mem_.reserve(320);
}

static bool loadRFromFile(const std::string& filename)
{
    std::FILE* f = std::fopen(filename.c_str(), "rb");
    if (!f) { return false; }
    char magic[8] = { 0 };
    if (!readBinPOD(f, magic, 8) || std::memcmp(magic, kAdvSaveMagic, 8) != 0)
    {
        std::fclose(f);
        return false;
    }
    auto* sv = Save::getInstance();
    std::vector<Save::BaseInfo> base(1);
    if (!NewSave::readRecords(f, base)) { std::fclose(f); return false; }
    *(Save::BaseInfo*)sv = base[0];
    std::vector<ItemList> bag(ITEM_IN_BAG_COUNT);
    if (!NewSave::readRecords(f, bag)) { std::fclose(f); return false; }
    for (int i = 0; i < ITEM_IN_BAG_COUNT; i++) { sv->Items[i] = bag[i]; }
    auto& roles = sv->getRolesMem(); roles.clear();
    if (!NewSave::readRecords(f, roles)) { std::fclose(f); return false; }
    LOG("[kys] after roles: free={} largest={}\n", kys_heap_free(), kys_heap_largest());
    auto& items = sv->getItemsMem(); items.clear();
    if (!NewSave::readRecords(f, items)) { std::fclose(f); return false; }
    LOG("[kys] after items: free={} largest={}\n", kys_heap_free(), kys_heap_largest());
    auto& submaps = sv->getSubMapInfosMem(); submaps.clear();
    if (!NewSave::readRecords(f, submaps)) { std::fclose(f); return false; }
    LOG("[kys] after submaps: free={} largest={}\n", kys_heap_free(), kys_heap_largest());
    auto& magics = sv->getMagicsMem(); magics.clear();
    if (!NewSave::readRecords(f, magics)) { std::fclose(f); return false; }
    LOG("[kys] after magics: free={} largest={}\n", kys_heap_free(), kys_heap_largest());
    auto& shops = sv->getShopsMem(); shops.clear();
    if (!NewSave::readRecords(f, shops)) { std::fclose(f); return false; }
    std::fclose(f);
    return true;
}

bool Save::load(int num)
{
    auto slot = resolveSlot(num, ZIP_SAVE);
    if (!slot)
    {
        return false;
    }

    ZipFile2 zip;
    if (slot->zipped)
    {
        zip.openRead(slot->archive());
        if (!zip.opened() && !slot->hasLooseFiles(filefunc::fileExist)) return false;
    }

    std::string filenamedb = slot->database();
    bool ok = false;
    if (zip.opened())
    {
        // read R part from zip entry "1.db"
        std::string content = zip.readFile("1.db");
        std::string tmp = bundledSlot(99).database();
        if (filefunc::writeStringToFile(content, tmp))
        {
            ok = loadRFromFile(tmp);
            filefunc::removeFile(tmp);
        }
    }
    else
    {
        ok = loadRFromFile(filenamedb);
    }
    if (!ok) { return false; }
    updateAllPtrVector();

    // S/D 图层与事件数据: keep on SD, loaded on demand per submap (adv_kys)
    auto submap_count = submap_infos_.size();
    for (int i = 0; i < (int)submap_infos_mem_.size(); i++)
    {
        submap_infos_mem_[i].fileSlot_ = (int16_t)(submap_infos_mem_[i].ID >= 0 ? submap_infos_mem_[i].ID : i);
    }
    setSubMapDataFiles(slot->layers(), slot->events());
    makeMapsAndRepairID();
    return true;
}

bool Save::save(int num)
{
    auto slot = bundledSlot(num);
    WebStorageWrite flush;
    auto submap_count = submap_infos_mem_.size();
    auto writeAll = [&](const std::string& layers_path, const std::string& events_path) -> bool
    {
        FILE* fl = std::fopen(layers_path.c_str(), "wb");
        FILE* fe = std::fopen(events_path.c_str(), "wb");
        if (!fl || !fe) { if (fl) std::fclose(fl); if (fe) std::fclose(fe); return false; }
        bool ok = true;
        const size_t lsz = sizeof(MAP_INT) * SUBMAP_LAYER_COUNT * SUBMAP_COORD_COUNT * SUBMAP_COORD_COUNT;
        const size_t dsz = sizeof(SubMapEvent) * SUBMAP_EVENT_COUNT;
        for (size_t i = 0; i < submap_count && ok; i++)
        {
            auto& sm = submap_infos_mem_[i];
            if (sm.fileSlot_ < 0) sm.fileSlot_ = (int16_t)(sm.ID >= 0 ? sm.ID : (int)i);
            sm.ensureLoaded();
            // unpack the palette-compressed layers back to int16
            MAP_INT* buf = (MAP_INT*)std::malloc(sizeof(MAP_INT) * kSmCellsOne);
            if (!buf) { ok = false; break; }
            for (int layer = 0; layer < SUBMAP_LAYER_COUNT && ok; layer++)
            {
                int16_t* pal = g_sm_pal + layer * 256;
                int n = g_sm_pal_n[layer];
                const uint8_t* src = g_sm_cells[layer];
                for (int j = 0; j < kSmCellsOne; j++) { int k = src ? src[j] : 0; buf[j] = (k < n) ? pal[k] : 0; }
                if (std::fwrite(buf, 1, sizeof(MAP_INT) * kSmCellsOne, fl) != sizeof(MAP_INT) * kSmCellsOne) ok = false;
            }
            std::free(buf);
            for (int c = 0; c < kSmEvChunks && ok; c++)
            {
                if (std::fwrite(g_sm_events_ch[c], 1, sizeof(SubMapEvent) * kSmEvChunkN, fe) != sizeof(SubMapEvent) * kSmEvChunkN) ok = false;
            }
        }
        std::fclose(fl); std::fclose(fe);
        return ok;
    };
    if (ZIP_SAVE)
    {
        std::string tmp_l = slot.directory + "/allsin.tmp";
        std::string tmp_e = slot.directory + "/alldef.tmp";
        std::string tmp = bundledSlot(99).database();
        if (!saveRToFile(tmp)) { return false; }
        if (!writeAll(tmp_l, tmp_e)) { return false; }
        ZipFile2 zip;
        zip.create(flush.track(slot.archive()));
        zip.addFile("s1.grp", tmp_l);
        zip.addFile("d1.grp", tmp_e);
        zip.addFile("1.db", tmp);
        filefunc::removeFile(tmp_l); filefunc::removeFile(tmp_e); filefunc::removeFile(tmp);
        return true;
    }
    if (!saveRToFile(flush.track(slot.database()))) { return false; }
    return writeAll(flush.track(slot.layers()), flush.track(slot.events()));
}

void Save::resetRData(const std::vector<RoleSave>& newData)
{
    roles_mem_.clear();
    for (int i = 0; i < newData.size(); i++)
    {
        roles_mem_.emplace_back();
        auto& r = roles_mem_.back();
        static_cast<RoleSave&>(r) = newData[i];
        r.RealIDRef() = r.ID;
        r.ID = i;
    }
    updateAllPtrVector();
}

Role* Save::getTeamMate(int i)
{
    if (i < 0 || i >= TEAMMATE_COUNT)
    {
        return nullptr;
    }
    int r = Team[i];
    if (r < 0 || r >= roles_mem_.size())
    {
        return nullptr;
    }
    return roles_[r];
}

Item* Save::getItemByBagIndex(int i)
{
    if (i < 0 || i >= ITEM_IN_BAG_COUNT)
    {
        return nullptr;
    }
    int r = Items[i].ItemID;
    if (r < 0 || r >= items_mem_.size())
    {
        return nullptr;
    }
    return items_[r];
}

int Save::getItemCountByBagIndex(int i)
{
    return Items[i].Count;
}

int Save::getItemCountInBag(Item* item)
{
    return getItemCountInBag(item->ID);
}

std::vector<std::tuple<Item*, int>> Save::getAvailableEquipItems()
{
    std::vector<std::tuple<Item*, int>> ret = {};
    for (int i = 0; i < ITEM_IN_BAG_COUNT; i++)
    {
        auto id = Items[i].ItemID;
        auto count = Items[i].Count;
        if (id < 0)
        {
            break;
        }
        if (count <= 0)
        {
            continue;
        }
        auto item = getItem(id);
        if (item && (item->ItemType == 4))
        // if (item && (item->ItemType == 3 || item->ItemType == 4))
        {
            ret.emplace_back(item, count);
        }
    }
    return ret;
}

int Save::getItemCountInBag(int item_id)
{
    for (int i = 0; i < ITEM_IN_BAG_COUNT; i++)
    {
        auto id = Items[i].ItemID;
        if (id < 0)
        {
            break;
        }
        if (id == item_id)
        {
            return Items[i].Count;
        }
    }
    return 0;
}

int Save::getMoneyCountInBag()
{
    return getItemCountInBag(Item::MoneyItemID);
}

void Save::makeMapsAndRepairID()
{
    // adv_kys: no name maps (linear scan in getXXXByName)
    int count = 0;
    for (auto& i : roles_) { i->ID = count++; }
    count = 0;
    for (auto& i : magics_) { i->ID = count++; }
    count = 0;
    for (auto& i : items_) { i->ID = count++; }
    count = 0;
    for (auto& i : submap_infos_) { i->ID = count++; }
}

Magic* Save::getRoleLearnedMagic(Role* r, int i)
{
    if (i < 0 || i >= ROLE_MAGIC_COUNT)
    {
        return nullptr;
    }
    return getMagic(r->MagicID[i]);
}

int Save::getRoleLearnedMagicLevelIndex(Role* r, Magic* m)
{
    for (int i = 0; i < ROLE_MAGIC_COUNT; i++)
    {
        if (r->MagicID[i] == m->ID)
        {
            return r->getRoleMagicLevelIndex(i);
        }
    }
    return -1;
}


extern "C" void save_table_preload() { Save::getInstance()->preload(); }
