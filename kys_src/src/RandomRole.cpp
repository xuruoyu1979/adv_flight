#include "RandomRole.h"
#include "Random.h"
#include "GameUtil.h"

RandomRole::RandomRole()
{
    setShowButton(false);
    setShowRandomProperties(true);
    action_menu_ = std::make_shared<Menu>();
#ifdef ESP_PLATFORM
    // adv_kys: physical 240x135 layout - buttons row at bottom
    // logical coords (1280x720): 24..240 phys -> 128..1280 logical
    action_menu_->setPosition(128, 661);
    action_menu_->setSize(1067, 53);
    button_random_ = action_menu_->addChild<Button>(0, 0);
    button_random_->setText("隨機");
    button_random_->setFontSize(10);
    button_ok_ = action_menu_->addChild<Button>(373, 0);
    button_ok_->setText("確定");
    button_ok_->setFontSize(10);
    button_cancel_ = action_menu_->addChild<Button>(747, 0);
    button_cancel_->setText("取消");
    button_cancel_->setFontSize(10);
    action_menu_->setStartItem(1);      // adv_kys: default to 確定 so Enter confirms
    addChild(action_menu_);
    // adv_kys: no decorative Head card on the physical screen (it is 250x90)
#else
    action_menu_->setPosition(430, 655);
    action_menu_->setSize(420, 60);
    action_menu_->setStartItem(1);      // adv_kys: default to 確定 so Enter confirms
    button_random_ = action_menu_->addChild<Button>(0, 0);
    button_random_->setText("隨機");
    button_random_->setFontSize(26);
    button_ok_ = action_menu_->addChild<Button>(150, 0);
    button_ok_->setText("確定");
    button_ok_->setFontSize(26);
    button_cancel_ = action_menu_->addChild<Button>(300, 0);
    button_cancel_->setText("取消");
    button_cancel_->setFontSize(26);
    addChild(action_menu_);
    head_ = addChild<Head>(-290, 100);
#endif
    if (!head_) { head_ = std::make_shared<Head>(); }
}

RandomRole::~RandomRole()
{
}

void RandomRole::onEntrance()
{
    randomizeRole();
    action_menu_->onEntrance();
}

void RandomRole::randomizeRole()
{
    if (role_ == nullptr)
    {
        return;
    }

    RandomDouble r;
    role_->MaxHP = 25 + r.rand_int(26);
    role_->HP = role_->MaxHP;
    role_->MaxMP = 25 + r.rand_int(26);
    role_->MP = role_->MaxMP;
    role_->MPType = r.rand_int(2);
    role_->IncLife = 1 + r.rand_int(10);
    role_->Attack = 25 + r.rand_int(6);
    role_->Speed = 25 + r.rand_int(6);
    role_->Defence = 25 + r.rand_int(6);
    role_->Medicine = 25 + r.rand_int(6);
    role_->UsePoison = 25 + r.rand_int(6);
    role_->Detoxification = 25 + r.rand_int(6);
    role_->Fist = 25 + r.rand_int(6);
    role_->Sword = 25 + r.rand_int(6);
    role_->Knife = 25 + r.rand_int(6);
    role_->Unusual = 25 + r.rand_int(6);
    role_->HiddenWeapon = 25 + r.rand_int(6);
    role_->IQ = 1 + r.rand_int(100);
    for (auto& e:role_->EquipMagic)
    {
        e = role_->MagicID[0];
    }
}

void RandomRole::onPressedOK()
{
    int action = action_menu_->getResult();
    if (action < 0)
    {
        return;
    }

    action_menu_->setExit(false);
    action_menu_->setResult(-1);
    if (action == 0)
    {
            randomizeRole();
        action_menu_->onEntrance();
    }
    else if (action == 1)
    {
        exitWithResult(0);
    }
    else if (action == 2)
    {
        exitWithResult(-1);
    }
}

void RandomRole::draw()
{
    Engine::getInstance()->fillColor({ 0, 0, 0, 192 }, 0, 0, -1, -1);
    if (head_) { head_->setRole(role_); }
    UIStatus::draw();
}
