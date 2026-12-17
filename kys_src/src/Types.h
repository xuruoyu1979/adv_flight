#pragma once
#include "Point.h"
#include <cstdint>
#include <string>
#include <vector>

using MAP_INT = int16_t;

template <typename T>
struct MapSquare
{
    MapSquare() {}

    MapSquare(int size) :
        MapSquare() { resize(size); }

    ~MapSquare()
    {
        if (data_)
        {
            delete[] data_;
        }
    }

    //不会保留原始数据
    void resize(int x)
    {
        if (data_)
        {
            delete[] data_;
        }
        data_ = new T[x * x];
        line_ = x;
    }

    T& data(int x, int y) { return data_[x + line_ * y]; }

    T& data(int x) { return data_[x]; }

    int size() { return line_; }

    int squareSize() { return line_ * line_; }

    void setAll(T v)
    {
        for (int i = 0; i < squareSize(); i++)
        {
            data_[i] = v;
        }
    }

    void copyTo(MapSquare* ms)
    {
        for (int i = 0; i < squareSize(); i++)
        {
            ms->data_[i] = data_[i];
        }
    }

    void copyFrom(MapSquare* ms)
    {
        for (int i = 0; i < squareSize(); i++)
        {
            data_[i] = ms->data_[i];
        }
    }

private:
    T* data_ = nullptr;
    int line_ = 0;
};

using MapSquareInt = MapSquare<MAP_INT>;

//前置声明
struct Role;
struct Item;
struct Magic;
struct SubMapInfo;
struct Shop;
class Save;

enum
{
    SUBMAP_COORD_COUNT = 64,
    SUBMAP_LAYER_COUNT = 6,
    MAINMAP_COORD_COUNT = 480,
    SUBMAP_EVENT_COUNT = 200,    //单场景最大事件数
    ITEM_IN_BAG_COUNT = 1000,    //最大物品数
    TEAMMATE_COUNT = 6,          //最大队伍人员数
};

enum
{
    ROLE_MAGIC_COUNT = 10,
    ROLE_TAKING_ITEM_COUNT = 4,

    MAX_MAGIC_LEVEL = 999,
    MAX_MAGIC_LEVEL_INDEX = 9,

    ROLE_INTERNAL_COUNT = 4,
};

enum
{
    SHOP_ITEM_COUNT = 5,
};

enum class ActType_t : int
{
    None = -1,
    Medcine,
    Fist,
    Sword,
    Knife,
    Unusual,
};

enum class OperationType_t : int
{
    None = -1,
    Light,
    Heavy,
    Long,
    Slash,
    Item,
};

using AT = ActType_t;
using OT = OperationType_t;

//成员函数若是开头大写，并且无下划线，则可以直接访问并修改

//存档中的角色数据
struct RoleSave
{
public:
    int16_t ID;
    int8_t HeadID, IncLife, UnUse;
    int8_t Sexual;                   //性别 0-男 1 女 2 其他
    int8_t Level;
    int Exp;
    int16_t HP, MaxHP;
    int8_t Hurt, Poison, PhysicalPower;
    int ExpForMakeItem;
    int16_t Equip0, Equip1;
    //int Frame[15];    //动作帧数，改为不在此处保存，故实际无用，另外延迟帧数对效果几乎无影响，废弃
    int8_t EquipMagic[4];     //装备武学
    int8_t EquipMagic2[4];    //装备被动武学
    int16_t EquipItem;         //装备物品
    int8_t MPType;
    int16_t MP, MaxMP;
    int8_t Attack, Speed, Defence, Medicine, UsePoison, Detoxification, AntiPoison, Fist, Sword, Knife, Unusual, HiddenWeapon;
    int8_t Knowledge, Morality, AttackWithPoison, AttackTwice, IQ;
    int16_t Fame;
    int16_t PracticeItem;
    int ExpForItem;
    int8_t MagicID[ROLE_MAGIC_COUNT];
    int16_t MagicLevel[ROLE_MAGIC_COUNT];
    int16_t TakingItem[ROLE_TAKING_ITEM_COUNT];
    int8_t TakingItemCount[ROLE_TAKING_ITEM_COUNT];
    int8_t InternalID[ROLE_INTERNAL_COUNT], InternalLevel[ROLE_INTERNAL_COUNT];
    std::string Name, Nick;
};

//实际的角色数据，基类之外的通常是战斗属性
struct Role : public RoleSave
{
public:
    int16_t Team = 0;
    int16_t Moved = 0;
    int Auto = 0;

    struct ShowString
    {
        struct Color_t
        {
            uint8_t r, g, b, a;
        };

        std::string Text;
        Color_t Color;
        int16_t Size = 0;
    };

    //显示文字效果使用
    struct ActionShowInfo
    {
        std::vector<ShowString> ShowStrings;
        int16_t BattleHurt = 0;
        int16_t ProgressChange = 0;
        int16_t Effect = -1;

        ActionShowInfo()
        {
            clear();
        }

        void clear()
        {
            ShowStrings.clear();
            BattleHurt = 0;
            ProgressChange = 0;
            Effect = -1;
        }
    };

    // adv_kys: battle-only fields moved out of line (saves 80 B per Role)
    struct RoleExtra
    {
        ActionShowInfo Show;
        Pointf Pos;
        Pointf RealTowards;
        Pointf Velocity;
        Pointf Acceleration;
        // battle-only fields moved out of line (adv_kys)
        int16_t AI_Action = 0;
        int16_t AI_MoveX = 0, AI_MoveY = 0, AI_ActionX = 0, AI_ActionY = 0;
        Magic* AI_Magic = nullptr;
        Item* AI_Item = nullptr;
        int16_t Network_Action = 0;
        int16_t Network_MoveX = 0, Network_MoveY = 0, Network_ActionX = 0, Network_ActionY = 0;
        Magic* Network_Magic = nullptr;
        Item* Network_Item = nullptr;
        int16_t RealID = -1;
        bool Networked = false;
        bool Competing = false;
        int16_t HurtFrame = 0, CoolDown = 0, Attention = 0, Invincible = 0, Frozen = 0, Shake = 0;
        int16_t HaveAction = 0, ActType = -1, ActFrame = 0, PreActTimer = 0;
        int16_t OperationType = -1, OperationCount = 0, HurtThisFrame = 0, FindingWay = 0;
        int16_t Breathless = 0;
        Magic* UsingMagic = nullptr;
        Item* UsingItem = nullptr;
        int16_t WalkingStep = 0;
        int16_t Sheild = 0;
        MapSquare<Role*>* position_layer_ = nullptr;
        int16_t FaceTowards = 0, Dead = 0, Step = 0;
        int16_t Pic = 0, BattleSpeed = 0;
        int ExpGot = 0;
        int16_t FightFrame[5] = { -1 };
        int16_t FightingFrame = 0;
        int16_t Acted = 0;
        int16_t ActTeam = 0;
        int16_t SelectedMagic = -1;
        int16_t Progress = 0;
    };
    RoleExtra* extra_ = nullptr;

    ActionShowInfo& ShowRef()
    {
        if (!extra_) { extra_ = new RoleExtra(); }
        return extra_->Show;
    }
    const ActionShowInfo& ShowRef() const { return extra_ ? extra_->Show : emptyShow(); }
    static const ActionShowInfo& emptyShow() { static ActionShowInfo e; return e; }

    Pointf& PosRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->Pos; }
    Pointf& RealTowardsRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->RealTowards; }
    Pointf& VelocityRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->Velocity; }
    Pointf& AccelerationRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->Acceleration; }
    const Pointf& PosRef() const { static Pointf z; return extra_ ? extra_->Pos : z; }
    const Pointf& RealTowardsRef() const { static Pointf z; return extra_ ? extra_->RealTowards : z; }
    const Pointf& VelocityRef() const { static Pointf z; return extra_ ? extra_->Velocity : z; }
    const Pointf& AccelerationRef() const { static Pointf z; return extra_ ? extra_->Acceleration : z; }
    int16_t& AI_ActionRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->AI_Action; }
    int16_t& AI_MoveXRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->AI_MoveX; }
    int16_t& AI_MoveYRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->AI_MoveY; }
    int16_t& AI_ActionXRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->AI_ActionX; }
    int16_t& AI_ActionYRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->AI_ActionY; }
    Magic*& AI_MagicRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->AI_Magic; }
    Item*& AI_ItemRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->AI_Item; }
    int16_t& Network_ActionRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->Network_Action; }
    int16_t& Network_MoveXRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->Network_MoveX; }
    int16_t& Network_MoveYRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->Network_MoveY; }
    int16_t& Network_ActionXRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->Network_ActionX; }
    int16_t& Network_ActionYRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->Network_ActionY; }
    Magic*& Network_MagicRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->Network_Magic; }
    Item*& Network_ItemRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->Network_Item; }
    int16_t& RealIDRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->RealID; }
    bool& NetworkedRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->Networked; }
    bool& CompetingRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->Competing; }
    int16_t& HurtFrameRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->HurtFrame; }
    int16_t& CoolDownRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->CoolDown; }
    int16_t& AttentionRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->Attention; }
    int16_t& InvincibleRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->Invincible; }
    int16_t& FrozenRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->Frozen; }
    int16_t& ShakeRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->Shake; }
    int16_t& HaveActionRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->HaveAction; }
    int16_t& ActTypeRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->ActType; }
    int16_t& ActFrameRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->ActFrame; }
    int16_t& PreActTimerRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->PreActTimer; }
    int16_t& OperationTypeRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->OperationType; }
    int16_t& OperationCountRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->OperationCount; }
    int16_t& HurtThisFrameRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->HurtThisFrame; }
    int16_t& FindingWayRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->FindingWay; }
    int16_t& BreathlessRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->Breathless; }
    Magic*& UsingMagicRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->UsingMagic; }
    Item*& UsingItemRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->UsingItem; }
    int16_t& WalkingStepRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->WalkingStep; }
    int16_t& SheildRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->Sheild; }
    MapSquare<Role*>*& position_layer_Ref() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->position_layer_; }
    int16_t& FaceTowardsRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->FaceTowards; }
    int16_t& DeadRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->Dead; }
    int16_t& StepRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->Step; }
    int16_t& PicRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->Pic; }
    int16_t& BattleSpeedRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->BattleSpeed; }
    int& ExpGotRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->ExpGot; }
    int16_t& FightingFrameRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->FightingFrame; }
    int16_t& ActedRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->Acted; }
    int16_t& ActTeamRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->ActTeam; }
    int16_t& SelectedMagicRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->SelectedMagic; }
    int16_t& ProgressRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->Progress; }
    int16_t* FightFrameRef() { if (!extra_) { extra_ = new RoleExtra(); } return extra_->FightFrame; }


    Role() = default;
    Role(const Role& o) : RoleSave(o)
    {
        if (o.extra_) { extra_ = new RoleExtra(*o.extra_); }
    }
    Role& operator=(const Role& o)
    {
        if (this == &o) return *this;
        static_cast<RoleSave&>(*this) = o;
        copyExtraFrom(o);
        return *this;
    }
    ~Role() { delete extra_; }
    void copyExtraFrom(const Role& o)
    {
        if (o.extra_) { if (!extra_) extra_ = new RoleExtra(); *extra_ = *o.extra_; }
        else { delete extra_; extra_ = nullptr; }
    }

private:
    int16_t X_ = 0, Y_ = 0;
    int16_t prevX_ = 0, prevY_ = 0;

public:

    void setRolePositionLayer(MapSquare<Role*>* l) { position_layer_Ref() = l; }

    void setPosition(int x, int y);

    void setPositionOnly(int x, int y)
    {
        X_ = x;
        Y_ = y;
    }

    void setPrevPosition(int x, int y)
    {
        prevX_ = x;
        prevY_ = y;
    }

    void resetPosition() { setPosition(prevX_, prevY_); }

    int X() { return X_; }

    int Y() { return Y_; }

    //带role的，表示后面的参数是人物武功栏
    int getRoleShowLearnedMagicLevel(int i);
    int getRoleMagicLevelIndex(int i);

    int getLearnedMagicCount();
    int getMagicLevelIndex(Magic* magic);
    int getMagicLevelIndex(int magic_id);
    int getMagicOfRoleIndex(Magic* magic);
    int getEquipMagicOfRoleIndex(Magic* magic);

    std::vector<Magic*> getLearnedMagics();

    void limit();

    int learnMagic(Magic* magic);
    int learnMagic(int magic_id);

    bool isAuto() { return Auto != 0 || Team != 0; }

    void addShowString(std::string text, ShowString::Color_t color = { 255, 255, 255, 255 }, int size = 28) { ShowRef().ShowStrings.push_back({ text, color, (int16_t)size }); }

    void clearShowStrings() { if (extra_) extra_->Show.ShowStrings.clear(); }

    int movedDistance() { return abs(X_ - prevX_) + abs(Y_ - prevY_); }

    int getActProperty(int type)
    {
        switch (type)
        {
        case 0: return Medicine; break;
        case 1: return Fist; break;
        case 2: return Sword; break;
        case 3: return Knife; break;
        case 4: return Unusual; break;
        }
        return 0;
    }

    bool canUseItem(Item* i);
    void useItem(Item* i);
    void levelUp();
    bool canLevelUp();
    int getLevelUpExp(int level);
    bool canFinishedItem();
    int getFinishedExpForItem(Item* i);

    void equip(Item* i);

    //以下3个函数的返回值为需要显示的数值
    int medicine(Role* r2);
    int detoxification(Role* r2);
    int usePoison(Role* r2);

public:

public:

public:

public:
    //以下用于一些被动移动的计算，例如闪身，击退等，主动移动可以直接修改坐标
    int16_t HurtFrame = 0;      //正在受到伤害
    int16_t CoolDown = 0;       //冷却
    int16_t Attention = 0;      //出场
    int16_t Invincible = 0;     //无敌时间
    int16_t Frozen = 0;         //静止时间
    int16_t Shake = 0;          //震动时间

    int16_t HaveAction = 0;        //开始行动
    int16_t ActType = -1;          //医拳剑刀特
    int16_t ActFrame = 0;          //行动帧数
    int16_t PreActTimer = 0;       //上次行动的时间
    int16_t OperationType = -1;    //0-点攻击，1-面攻击，2-远程，3-闪身， 4-物品，5-防御
    int16_t OperationCount = 0;    //使用同一攻击的计数
    int16_t HurtThisFrame = 0;     //一帧内受到伤害累积
    int16_t FindingWay = 0;        //ai正在找路

    double Posture = 0;    //架势，用于格挡崩防等
    int16_t Breathless = 0;    //气绝

    int16_t WalkingStep = 0;    //行走步数，在不行动且有位移时会增加

    int16_t Sheild = 0;    //被攻击或格挡会掉盾，盾为0时才会掉血

public:
    static Role* getMaxValue()
    {
        static Role max_role_value;
        return &max_role_value;
    }

    static std::vector<int>& level_up_list()
    {
        static std::vector<int> list;
        return list;
    }

    static void setMaxValue();
    static void setLevelUpList();
    void resetBattleInfo();
};

//存档中的物品数据
struct ItemSave
{
    int16_t ID;    
    int8_t MagicID, HiddenWeaponEffectID, User, EquipType, ShowIntroduction;
    int8_t ItemType;    //0剧情，1装备，2秘笈，3药品，4暗器
    int8_t UnKnown5, UnKnown6, UnKnown7;
    int16_t AddHP, AddMaxHP;
    int8_t AddPoison, AddPhysicalPower, ChangeMPType;
    int16_t AddMP, AddMaxMP;
    int8_t AddAttack, AddSpeed, AddDefence, AddMedicine, AddUsePoison, AddDetoxification, AddAntiPoison;
    int8_t AddFist, AddSword, AddKnife, AddUnusual, AddHiddenWeapon, AddKnowledge, AddMorality, AddAttackTwice, AddAttackWithPoison;
    int8_t OnlySuitableRole, NeedMPType;
    int16_t NeedMP;
    int8_t NeedAttack, NeedSpeed, NeedUsePoison, NeedMedicine, NeedDetoxification;
    int8_t NeedFist, NeedSword, NeedKnife, NeedUnusual, NeedHiddenWeapon, NeedIQ;
    int NeedExp, NeedExpForMakeItem, NeedMaterial;
    int8_t MakeItem[5], MakeItemCount[5];
    std::string Name;
    std::string Introduction;
};

//实际的物品数据
struct Item : ItemSave
{
public:
    static int MoneyItemID;
    static int CompassItemID;

public:
    bool isCompass();
    static void setSpecialItems();
};

//存档中的武学数据（无适合对应翻译，而且武侠小说中的武学近于魔法，暂且如此）
struct MagicSave
{
    int16_t ID;
    int8_t Unknown[5];
    int8_t SoundID;
    int8_t MagicType;    //1-拳，2-剑，3-刀，4-特殊
    int8_t EffectID;
    int8_t HurtType;          //0-普通，1-吸取MP
    int8_t AttackAreaType;    //0-点，1-线，2-十字，3-面
    int8_t NeedMP, WithPoison;
    int16_t Attack[10];
    int8_t SelectDistance[10], AttackDistance[10], AddMP[10], HurtMP[10];
    std::string Name;
};

struct Magic : MagicSave
{
    int calNeedMP(int level_index) { return NeedMP * ((level_index + 2) / 2); }

    int calMaxLevelIndexByMP(int mp, int max_level);
};

//存档中的子场景数据
//约定：Scene表示游戏中运行的某个Element实例，而Map表示存储的数据
struct SubMapInfoSave
{
    int16_t ID;
    int16_t ExitMusic, EntranceMusic;
    int16_t JumpSubMap, EntranceCondition;
    int16_t MainEntranceX1, MainEntranceY1, MainEntranceX2, MainEntranceY2;
    int16_t EntranceX, EntranceY;
    int16_t ExitX[3], ExitY[3];
    int16_t JumpX, JumpY, JumpReturnX, JumpReturnY;
    std::string Name;
};

//场景事件数据
struct SubMapEvent
{
    //event1为主动触发，event2为物品触发，event3为经过触发
    MAP_INT CannotWalk, Index, Event1, Event2, Event3, CurrentPic, EndPic, BeginPic, PicDelay;

private:
    MAP_INT X_, Y_;

public:
    MAP_INT X() { return X_; }

    MAP_INT Y() { return Y_; }

    void setPosition(int x, int y, SubMapInfo* submap_record);

    void setPic(int pic)
    {
        BeginPic = pic;
        CurrentPic = pic;
        EndPic = pic;
    }
};

//实际的场景数据
struct SubMapInfo : public SubMapInfoSave
{
public:
    // adv_kys: layer/event data is not resident; it is fetched from SD into a
    // shared cache slot on demand (see Save::ensureSubMapLoaded).
    int16_t fileSlot_ = -1;
    void ensureLoaded();
    static MAP_INT*& cacheLayers();
    static SubMapEvent*& cacheEvents();
    static int16_t& cacheSlot();
    static SubMapEvent* eventPtr(int i);

    MAP_INT layerValue(int layer, int x, int y);
    void setLayerValue(int layer, int x, int y, MAP_INT v);

    MAP_INT LayerData(int layer, int x, int y)
    {
        return layerValue(layer, x, y);
    }

    MAP_INT Earth(int x, int y)
    {
        return LayerData(0, x, y);
    }
    void setEarth(int x, int y, MAP_INT v) { setLayerValue(0, x, y, v); }

    MAP_INT Building(int x, int y)
    {
        return LayerData(1, x, y);
    }
    void setBuilding(int x, int y, MAP_INT v) { setLayerValue(1, x, y, v); }

    MAP_INT Decoration(int x, int y)
    {
        return LayerData(2, x, y);
    }

    MAP_INT EventIndex(int x, int y)
    {
        return LayerData(3, x, y);
    }
    void setEventIndex(int x, int y, MAP_INT v) { setLayerValue(3, x, y, v); }

    MAP_INT BuildingHeight(int x, int y)
    {
        return LayerData(4, x, y);
    }

    MAP_INT DecorationHeight(int x, int y)
    {
        return LayerData(5, x, y);
    }

    SubMapEvent* Event(int x, int y)
    {
        int i = EventIndex(x, y);
        return Event(i);
    }

    SubMapEvent* Event(int i)
    {
        if (i < 0 || i >= SUBMAP_EVENT_COUNT)
        {
            return nullptr;
        }
        ensureLoaded();
        return eventPtr(i);
    }
};

//存档中的商店数据
struct ShopSave
{
    int ItemID[SHOP_ITEM_COUNT], Total[SHOP_ITEM_COUNT], Price[SHOP_ITEM_COUNT];
};

//实际商店数据
struct Shop : ShopSave
{
};