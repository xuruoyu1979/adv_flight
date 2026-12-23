#include "UISave.h"
#include "Event.h"
#include "MainScene.h"
#include "Save.h"
#include "SubScene.h"
#include "UI.h"
#include "filefunc.h"
#include "GameUtil.h"

UISave::UISave()
{
    std::vector<std::string> strings;
    auto get_save_time = [](int i) -> std::string
    {
        auto filename = Save::getInstance()->slotFilename(i);
        auto str = filefunc::getFileTime(filename);
        if (str.empty())
        {
            str = "-------------------";
        }
        return str;
    };
    for (int i = 0; i <= 10; i++)
    {
        auto str = std::format("進度{:02}  {}", i, get_save_time(i));
        strings.push_back(str);
    }
    auto str = std::format("自動檔  {}", get_save_time(AUTO_SAVE_ID));
    strings.push_back(str);
    setStrings(strings);
    childs_[0]->setVisible(false);    //屏蔽进度0
    // adv_kys: 读档菜单默认高亮第一个真正存在的槽位，而不是槽1
    // （设备上往往只有 0.db，落到空槽确认后只会弹「存檔讀取失敗!」）。
    active_child_ = -1;
    for (int i = 1; i < (int)childs_.size(); i++)
    {
        auto filename = Save::getInstance()->slotFilename(i);
        if (!filename.empty() && !filefunc::getFileTime(filename).empty())
        {
            active_child_ = i;
            break;
        }
    }
    if (active_child_ < 0) { active_child_ = 1; }
    forceActiveChild(active_child_);
    arrange(0, 0, 0, 28);
}

UISave::~UISave()
{
}

void UISave::onEntrance()
{
    //存档时屏蔽自动档
    if (mode_ == 1)
    {
        childs_.back()->setVisible(false);
    }
}

void UISave::onPressedOK()
{
    checkActiveToResult();
    if (result_ >= 0)
    {
        if (mode_ == 0)
        {
            // adv_kys: 空槽直接提示，不进入「存檔讀取失敗!」弹窗路径
            auto filename = Save::getInstance()->slotFilename(result_);
            if (filename.empty() || filefunc::getFileTime(filename).empty())
            {
                auto text = std::make_shared<TextBox>();
                text->setText("該進度是空的");
                text->setFontSize(24);
                text->setTextColor({ 255, 0, 0 });
                text->runAtPosition(Engine::getInstance()->getUIWidth() / 2 - 100, 620);
                return;
            }
            setExit(load(result_));
        }
        if (mode_ == 1)
        {
            Event::getInstance()->arrangeBag();    //存档时会整理物品背包
            save(result_);
            setExit(true);
        }
    }
}

bool UISave::load(int r)
{
    auto sub_scene = getPointerFromRoot<SubScene>();    //可以知道在不在子场景中
    auto save = Save::getInstance();
    auto main_scene = MainScene::getInstance();
    if (save->load(r))
    {
        main_scene->setManPosition(save->MainMapX, save->MainMapY);
        if (save->InSubMap >= 0)
        {
            if (sub_scene)
            {
                sub_scene->forceJumpSubScene(save->InSubMap, save->SubMapX, save->SubMapY);
            }
            else
            {
                main_scene->forceEnterSubScene(save->InSubMap, save->SubMapX, save->SubMapY);
            }
        }
        else
        {
            if (sub_scene)
            {
                sub_scene->forceExit();
            }
        }
        UI::getInstance()->setExit(true);
        return true;
    }
    else
    {
        LOG("[kys] UISave: load slot {} failed (file={})\n", r, Save::getInstance()->slotFilename(r));
        auto text = std::make_shared<TextBox>();
        text->setText("存檔讀取失敗!");
        text->setFontSize(24);
        text->setTextColor({255, 0, 0});
        text->runAtPosition(Engine::getInstance()->getUIWidth() / 2 - 100, 620);
    }
    return false;
}

void UISave::save(int r)
{
    auto sub_scene = getPointerFromRoot<SubScene>();    //可以知道在不在子场景中
    auto save = Save::getInstance();
    auto main_scene = MainScene::getInstance();
    main_scene->getManPosition(save->MainMapX, save->MainMapY);
    if (sub_scene)
    {
        sub_scene->getManPosition(save->SubMapX, save->SubMapY);
        save->InSubMap = sub_scene->getMapInfo()->ID;
    }
    else
    {
        save->InSubMap = -1;
    }
    save->save(r);
}
