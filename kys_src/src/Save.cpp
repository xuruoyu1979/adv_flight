#include "Save.h"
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

// --- on-demand submap layer/event data (one shared 53.5 KB cache slot) ---
static MAP_INT* g_sm_layers = nullptr;
static SubMapEvent* g_sm_events = nullptr;
static int16_t g_sm_slot = -1;
static std::string g_layers_path, g_events_path;

MAP_INT*& SubMapInfo::cacheLayers() { return g_sm_layers; }
SubMapEvent*& SubMapInfo::cacheEvents() { return g_sm_events; }
int16_t& SubMapInfo::cacheSlot() { return g_sm_slot; }

static bool loadSubMapSlot(int slot)
{
    if (slot < 0) return false;
    if (!g_sm_layers) g_sm_layers = (MAP_INT*)std::malloc(sizeof(MAP_INT) * SUBMAP_LAYER_COUNT * SUBMAP_COORD_COUNT * SUBMAP_COORD_COUNT);
    if (!g_sm_events) g_sm_events = (SubMapEvent*)std::malloc(sizeof(SubMapEvent) * SUBMAP_EVENT_COUNT);
    if (!g_sm_layers || !g_sm_events) return false;
    bool ok = false;
    FILE* f = g_layers_path.empty() ? nullptr : std::fopen(g_layers_path.c_str(), "rb");
    if (f)
    {
        long off = (long)slot * (long)(sizeof(MAP_INT) * SUBMAP_LAYER_COUNT * SUBMAP_COORD_COUNT * SUBMAP_COORD_COUNT);
        std::fseek(f, off, SEEK_SET);
        ok = std::fread(g_sm_layers, 1, sizeof(MAP_INT) * SUBMAP_LAYER_COUNT * SUBMAP_COORD_COUNT * SUBMAP_COORD_COUNT, f) > 0;
        std::fclose(f);
    }
    if (!ok) std::memset(g_sm_layers, 0, sizeof(MAP_INT) * SUBMAP_LAYER_COUNT * SUBMAP_COORD_COUNT * SUBMAP_COORD_COUNT);
    ok = false;
    f = g_events_path.empty() ? nullptr : std::fopen(g_events_path.c_str(), "rb");
    if (f)
    {
        long off = (long)slot * (long)(sizeof(SubMapEvent) * SUBMAP_EVENT_COUNT);
        std::fseek(f, off, SEEK_SET);
        ok = std::fread(g_sm_events, 1, sizeof(SubMapEvent) * SUBMAP_EVENT_COUNT, f) > 0;
        std::fclose(f);
    }
    if (!ok) std::memset(g_sm_events, 0, sizeof(SubMapEvent) * SUBMAP_EVENT_COUNT);
    g_sm_slot = (int16_t)slot;
    return true;
}

void SubMapInfo::ensureLoaded()
{
    if (g_sm_slot == fileSlot_) return;
    loadSubMapSlot(fileSlot_);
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
    std::vector<Role> roles = sv->getRolesMem();
    NewSave::writeRecords(f, roles);
    std::vector<Item> items = sv->getItemsMem();
    NewSave::writeRecords(f, items);
    std::vector<SubMapInfo> submaps = sv->getSubMapInfosMem();
    NewSave::writeRecords(f, submaps);
    std::vector<Magic> magics = sv->getMagicsMem();
    NewSave::writeRecords(f, magics);
    std::vector<Shop> shops = sv->getShopsMem();
    NewSave::writeRecords(f, shops);
    std::fclose(f);
    return true;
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
    std::vector<Role> roles;
    if (!NewSave::readRecords(f, roles)) { std::fclose(f); return false; }
    std::vector<Item> items;
    if (!NewSave::readRecords(f, items)) { std::fclose(f); return false; }
    std::vector<SubMapInfo> submaps;
    if (!NewSave::readRecords(f, submaps)) { std::fclose(f); return false; }
    std::vector<Magic> magics;
    if (!NewSave::readRecords(f, magics)) { std::fclose(f); return false; }
    std::vector<Shop> shops;
    if (!NewSave::readRecords(f, shops)) { std::fclose(f); return false; }
    std::fclose(f);
    sv->setAllMem(std::move(roles), std::move(items), std::move(submaps), std::move(magics), std::move(shops));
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
            if (std::fwrite(g_sm_layers, 1, lsz, fl) != lsz) ok = false;
            if (std::fwrite(g_sm_events, 1, dsz, fe) != dsz) ok = false;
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
        r.RealID = r.ID;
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
    roles_by_name_.clear();
    magics_by_name_.clear();
    items_by_name_.clear();
    submap_infos_by_name_.clear();

    //有重名的，斟酌使用
    int count = 0;
    for (auto& i : roles_)
    {
        roles_by_name_[i->Name] = i;
        i->ID = count++;
    }
    count = 0;
    for (auto& i : magics_)
    {
        magics_by_name_[i->Name] = i;
        i->ID = count++;
    }
    count = 0;
    for (auto& i : items_)
    {
        items_by_name_[i->Name] = i;
        i->ID = count++;
    }
    count = 0;
    for (auto& i : submap_infos_)
    {
        submap_infos_by_name_[i->Name] = i;
        i->ID = count++;
    }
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

