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

    // S/D 图层与事件数据
    auto submap_count = submap_infos_.size();
    std::vector<char> sdata(submap_count * sdata_length_);
    std::vector<char> ddata(submap_count * ddata_length_);
    if (zip.opened())
    {
        zip.readFileToBuffer("s1.grp", sdata);
        zip.readFileToBuffer("d1.grp", ddata);
    }
    else
    {
        GrpIdxFile::readFile(slot->layers(), sdata.data(), submap_count * sdata_length_);
        GrpIdxFile::readFile(slot->events(), ddata.data(), submap_count * ddata_length_);
    }
    for (int i = 0; i < submap_count; i++)
    {
        auto ps = &(submap_infos_mem_[i].LayerData(0, 0, 0));
        auto pd = submap_infos_mem_[i].Event(0);
        memcpy(ps, sdata.data() + sdata_length_ * i, sdata_length_);
        memcpy(pd, ddata.data() + ddata_length_ * i, ddata_length_);
    }
    makeMapsAndRepairID();
    return true;
}

bool Save::save(int num)
{
    auto slot = bundledSlot(num);
    WebStorageWrite flush;
    if (ZIP_SAVE)
    {
        ZipFile2 zip;
        zip.create(flush.track(slot.archive()));
        std::string tmp = bundledSlot(99).database();
        if (!saveRToFile(tmp)) { return false; }
        auto submap_count = submap_infos_mem_.size();
        std::vector<char> sdata(submap_count * sdata_length_);
        std::vector<char> ddata(submap_count * ddata_length_);
        for (int i = 0; i < submap_count; i++)
        {
            auto ps = &(submap_infos_mem_[i].LayerData(0, 0, 0));
            auto pd = submap_infos_mem_[i].Event(0);
            memcpy(sdata.data() + sdata_length_ * i, ps, sdata_length_);
            memcpy(ddata.data() + ddata_length_ * i, pd, ddata_length_);
        }
        zip.addData("s1.grp", sdata.data(), sdata.size());
        zip.addData("d1.grp", ddata.data(), ddata.size());
        zip.addFile("1.db", tmp);
        filefunc::removeFile(tmp);
        return true;
    }
    if (!saveRToFile(flush.track(slot.database()))) { return false; }
    auto submap_count = submap_infos_mem_.size();
    std::vector<char> sdata(submap_count * sdata_length_);
    std::vector<char> ddata(submap_count * ddata_length_);
    for (int i = 0; i < submap_count; i++)
    {
        auto ps = &(submap_infos_mem_[i].LayerData(0, 0, 0));
        auto pd = submap_infos_mem_[i].Event(0);
        memcpy(sdata.data() + sdata_length_ * i, ps, sdata_length_);
        memcpy(ddata.data() + ddata_length_ * i, pd, ddata_length_);
    }
    GrpIdxFile::writeFile(flush.track(slot.layers()), sdata.data(), sdata.size());
    GrpIdxFile::writeFile(flush.track(slot.events()), ddata.data(), ddata.size());
    return true;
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

