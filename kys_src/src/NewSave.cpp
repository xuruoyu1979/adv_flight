#include "NewSave.h"

const std::vector<NewSave::FieldInfo>& NewSave::getFieldInfo(const std::string& name)
{
    if (name == "Base") { return getInstance()->base_; }
    if (name == "ItemList") { return getInstance()->item_list_; }
    if (name == "Role") { return getInstance()->role_; }
    if (name == "Item") { return getInstance()->item_; }
    if (name == "Magic") { return getInstance()->magic_; }
    if (name == "SubMapInfo") { return getInstance()->submapinfo_; }
    if (name == "Shop") { return getInstance()->shop_; }
    static std::vector<FieldInfo> empty;
    return empty;
}

