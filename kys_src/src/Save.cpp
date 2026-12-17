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
static bool ensureEventsLoaded(int chunk);
SubMapEvent* SubMapInfo::eventPtr(int i)
{
    if (i < 0 || i >= SUBMAP_EVENT_COUNT) return nullptr;
    int c = i / kSmEvChunkN;
    if (!ensureEventsLoaded(c)) return nullptr;
    return &g_sm_events_ch[c][i % kSmEvChunkN];
}
int16_t& SubMapInfo::cacheSlot() { return g_sm_slot; }

static const int kSmCells = SUBMAP_LAYER_COUNT * SUBMAP_COORD_COUNT * SUBMAP_COORD_COUNT;
static const int kSmCellsOne = SUBMAP_COORD_COUNT * SUBMAP_COORD_COUNT;

// per-layer / per-event-chunk load state for the current slot
static bool g_sm_layer_ok[SUBMAP_LAYER_COUNT] = {};
static bool g_sm_ev_ok[kSmEvChunks] = {};
static bool g_sm_pal_ok = false;

static void resetSlotState()
{
    for (int i = 0; i < SUBMAP_LAYER_COUNT; i++) g_sm_layer_ok[i] = false;
    for (int i = 0; i < kSmEvChunks; i++) g_sm_ev_ok[i] = false;
    g_sm_pal_ok = false;
}

static void loadSubMapSlot(int slot)
{
    // adv_kys: everything is loaded lazily (per layer / per event chunk) so a
    // sub scene starts without needing 24 KB of contiguous free heap.
    g_sm_slot = (int16_t)slot;
    resetSlotState();
}

static bool ensureLayerLoaded(int layer)
{
    if (layer < 0 || layer >= SUBMAP_LAYER_COUNT) return false;
    if (g_sm_layer_ok[layer]) return true;
    if (g_sm_slot < 0) return false;
    if (!g_sm_cells[layer]) g_sm_cells[layer] = (uint8_t*)std::malloc(kSmCellsOne);
    if (!g_sm_cells[layer]) return false;
    std::memset(g_sm_cells[layer], 0, kSmCellsOne);
    if (!g_sm_pal) g_sm_pal = (int16_t*)std::malloc(sizeof(int16_t) * SUBMAP_LAYER_COUNT * 256);
    if (!g_sm_pal_n) g_sm_pal_n = (uint16_t*)std::malloc(sizeof(uint16_t) * SUBMAP_LAYER_COUNT);
    if (!g_sm_pal || !g_sm_pal_n) return false;
    g_sm_pal_n[layer] = 0;
    bool ok = false;
    FILE* f = g_layers_path.empty() ? nullptr : std::fopen(g_layers_path.c_str(), "rb");
    if (f)
    {
        enum { CH = 256 };
        MAP_INT chunk[CH];
        long off = (long)g_sm_slot * (long)(sizeof(MAP_INT) * kSmCells) + (long)layer * (long)(sizeof(MAP_INT) * kSmCellsOne);
        std::fseek(f, off, SEEK_SET);
        int16_t* pal = g_sm_pal + layer * 256;
        int n = 0;
        uint8_t* dst = g_sm_cells[layer];
        ok = true;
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
        std::fclose(f);
        g_sm_pal_n[layer] = (uint16_t)n;
    }
    g_sm_layer_ok[layer] = ok;
    return ok;
}

static bool ensureEventsLoaded(int chunk)
{
    if (chunk < 0 || chunk >= kSmEvChunks) return false;
    if (g_sm_ev_ok[chunk]) return true;
    if (g_sm_slot < 0) return false;
    if (!g_sm_events_ch[chunk]) g_sm_events_ch[chunk] = (SubMapEvent*)std::malloc(sizeof(SubMapEvent) * kSmEvChunkN);
    if (!g_sm_events_ch[chunk]) return false;
    std::memset(g_sm_events_ch[chunk], 0, sizeof(SubMapEvent) * kSmEvChunkN);
    bool ok = false;
    FILE* f = g_events_path.empty() ? nullptr : std::fopen(g_events_path.c_str(), "rb");
    if (f)
    {
        long off = (long)g_sm_slot * (long)(sizeof(SubMapEvent) * SUBMAP_EVENT_COUNT) + (long)chunk * (long)(sizeof(SubMapEvent) * kSmEvChunkN);
        std::fseek(f, off, SEEK_SET);
        ok = std::fread(g_sm_events_ch[chunk], 1, sizeof(SubMapEvent) * kSmEvChunkN, f) > 0;
        std::fclose(f);
    }
    g_sm_ev_ok[chunk] = ok;
    return ok;
}

void SubMapInfo::ensureLoaded()
{
    if (g_sm_slot == fileSlot_) return;
    loadSubMapSlot(fileSlot_);
}

MAP_INT SubMapInfo::layerValue(int layer, int x, int y)
{
    ensureLoaded();
    if (!ensureLayerLoaded(layer)) return 0;
    int i = y * SUBMAP_COORD_COUNT + x;
    if (i < 0 || i >= kSmCellsOne) return 0;
    int k = g_sm_cells[layer][i];
    if (k >= g_sm_pal_n[layer]) return 0;
    return g_sm_pal[layer * 256 + k];
}

void SubMapInfo::setLayerValue(int layer, int x, int y, MAP_INT v)
{
    ensureLoaded();
    if (!ensureLayerLoaded(layer)) return;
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
        // adv_kys: copy the raw int16 layer / event blocks straight from the
        // currently loaded data files (no palette decode needed).
        const size_t lsz = sizeof(MAP_INT) * SUBMAP_LAYER_COUNT * SUBMAP_COORD_COUNT * SUBMAP_COORD_COUNT;
        const size_t dsz = sizeof(SubMapEvent) * SUBMAP_EVENT_COUNT;
        std::string tmp_l = layers_path + ".tmp", tmp_e = events_path + ".tmp";
        FILE* fi_l = g_layers_path.empty() ? nullptr : std::fopen(g_layers_path.c_str(), "rb");
        FILE* fi_e = g_events_path.empty() ? nullptr : std::fopen(g_events_path.c_str(), "rb");
        FILE* fo_l = std::fopen(tmp_l.c_str(), "wb");
        FILE* fo_e = std::fopen(tmp_e.c_str(), "wb");
        bool ok = fi_l && fi_e && fo_l && fo_e;
        if (ok)
        {
            char buf[1024];
            for (size_t i = 0; i < submap_count && ok; i++)
            {
                auto& sm = submap_infos_mem_[i];
                int slot_i = sm.fileSlot_ >= 0 ? sm.fileSlot_ : (sm.ID >= 0 ? sm.ID : (int)i);
                if (std::fseek(fi_l, (long)slot_i * (long)lsz, SEEK_SET) != 0) { ok = false; break; }
                for (size_t left = lsz; left > 0 && ok; )
                {
                    size_t nb = left < sizeof(buf) ? left : sizeof(buf);
                    if (std::fread(buf, 1, nb, fi_l) != nb || std::fwrite(buf, 1, nb, fo_l) != nb) ok = false;
                    left -= nb;
                }
                if (std::fseek(fi_e, (long)slot_i * (long)dsz, SEEK_SET) != 0) { ok = false; break; }
                for (size_t left = dsz; left > 0 && ok; )
                {
                    size_t nb = left < sizeof(buf) ? left : sizeof(buf);
                    if (std::fread(buf, 1, nb, fi_e) != nb || std::fwrite(buf, 1, nb, fo_e) != nb) ok = false;
                    left -= nb;
                }
            }
        }
        if (fi_l) std::fclose(fi_l);
        if (fi_e) std::fclose(fi_e);
        if (fo_l) std::fclose(fo_l);
        if (fo_e) std::fclose(fo_e);
        if (!ok) return false;
        filefunc::removeFile(layers_path);
        filefunc::removeFile(events_path);
        if (std::rename(tmp_l.c_str(), layers_path.c_str()) != 0) return false;
        if (std::rename(tmp_e.c_str(), events_path.c_str()) != 0) return false;
        if (g_layers_path == layers_path) { /* caller's data files still valid */ }
        return true;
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
