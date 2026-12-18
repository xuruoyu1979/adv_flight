#include "TitleScene.h"
extern "C" { uint32_t kys_heap_free(void); uint32_t kys_heap_largest(void); void platform_heap_dump(void); void esp_log_level_set(const char*, int); }
#include "Audio.h"
#include "BattleScene.h"
#include "Button.h"
#include "Font.h"
#include "GameUtil.h"
#include "INIReader.h"
#include "InputBox.h"
#include "MainScene.h"
#include "Menu.h"
#include "Random.h"
#include "RandomRole.h"
#include "SubScene.h"
#include "UISave.h"
#include "Video.h"
#include "Weather.h"
#include <cstdlib>

#ifdef __EMSCRIPTEN__
EM_ASYNC_JS(char*, readBrowserName, (const char* default_name), {
    const name = await Module['readPlayerName'](UTF8ToString(default_name));
    return name === null ? 0 : stringToNewUTF8(name);
});
#endif

int TitleScene::getTitleTextureID(int battle_mode)
{
    if (battle_mode == 2)
    {
        return 153;
    }
    return 154;
}

int TitleScene::getTitleTextureY(int texture_id)
{
    auto texture = TextureManager::getInstance()->getTexture("title", texture_id);
    if (texture == nullptr)
    {
        return 0;
    }
    texture->load();
    return (Engine::getInstance()->getUIHeight() - texture->h) / 2;
}

TitleScene::TitleScene()
{
    full_window_ = 1;
    battle_mode_ = GameUtil::getInstance()->getInt("game", "battle_mode");
    menu_ = std::make_shared<Menu>();
    menu_->setPosition(40, 590);
    // adv_kys: the original title labels were 26x6 px alpha-mask bitmaps
    // (title/3,4,6 - illegible on the 240x135 panel). Use the bitmap font
    // instead so the menu text is readable.
    {
        auto mkBtn = [&](int x, const char* label) {
            auto b = menu_->addChild<Button>(x, 0);
            b->setText(label);
            b->setFontSize(36);
            b->setHaveBox(false);
            b->setTextColor({ 230, 180, 80, 255 }, { 255, 255, 255, 255 }, { 255, 60, 60, 255 });
            return b;
        };
        mkBtn(0, "重新開始");
        mkBtn(400, "載入進度");
        mkBtn(800, "離開遊戲");
    }
    menu_load_ = std::make_shared<UISave>();
    menu_load_->setPosition(500, 300);
    //render_message_ = 1;

    if (battle_mode_ == 2)
    {
        auto pe1 = std::make_shared<ParticleExample>();
        pe1->setStyle(ParticleExample::FIRE);
        addChild(pe1);
        pe1->setPosition(490, 80);
        pe1->setSize(20, 20);
    }
    else if (battle_mode_ == 3)
    {
        auto pe1 = std::make_shared<ParticleExample>();
        pe1->setPosition(Engine::getInstance()->getWindowWidth() * 0.15, 0);
        pe1->setStyle(ParticleExample::RAIN);    //先设置位置，再设置样式，有var的问题
        pe1->setTotalParticles(2000);
        pe1->setPosVar({ float(Engine::getInstance()->getWindowWidth() * 0.85), -50 });
        pe1->resetSystem();
        pe1->setEmissionRate(200);
        pe1->setGravity({ 200, 50 });
        addChild(pe1);
    }
    //调试用代码
    //Save::getInstance()->load(5);
    RandomDouble rand;
    int k = rand.rand() * 139;
    k = 1;
    //Event::getInstance()->tryBattle(k, 0);

    //auto  p=std::make_shared<RunNodeFromJson>("../game/Scene.json");
    //addChild(p);
}

TitleScene::~TitleScene()
{
}

void TitleScene::draw()
{
    Engine::getInstance()->fillColor({ 0, 0, 0, 255 }, 0, 0, Engine::getInstance()->getWindowWidth(), Engine::getInstance()->getWindowHeight());
    if (title_hidden_) return;
    int title_texture_id = getTitleTextureID(battle_mode_);
    TextureManager::getInstance()->renderTexture("title", title_texture_id, 0, getTitleTextureY(title_texture_id));
    Font::getInstance()->draw(GameUtil::VERSION(), 28, 0, 0);
    return;
    //屏蔽随机头像
    int count = count_ / 20;
    int alpha = 255 - abs(255 - count_ % 510);
    count_++;
    if (alpha == 0)
    {
        RandomDouble r;
        head_id_ = r.rand_int(115);
        head_x_ = r.rand_int(1280 - 150);
        head_y_ = r.rand_int(800 - 150);
    }
    TextureManager::getInstance()->renderTexture("head", head_id_, head_x_, head_y_, { { 255, 255, 255, 255 }, uint8_t(alpha) });
    //TextureManager::getInstance()->renderTexture("title", 150, 240, 150, { 255,255,255,255 }, 255, 0.3, 0.3);
}

void TitleScene::dealEvent(EngineEvent& e)
{
    int r = menu_->run();
    LOG("[kys] after menu: free={} largest={}\n", kys_heap_free(), kys_heap_largest());
    if (r == 0)
    {
        Engine::getInstance()->gameControllerRumble(50, 50, 500);
        title_hidden_ = true;
        TextureManager::getInstance()->unloadGroup("title");
        LOG("[kys] after unload title: free={} largest={}\n", kys_heap_free(), kys_heap_largest());
        Font::getInstance()->clearBuffer();
        LOG("[kys] after clearBuffer: free={} largest={}\n", kys_heap_free(), kys_heap_largest());
        LOG("[kys] before Save::load(0): free={} largest={}\n", kys_heap_free(), kys_heap_largest());
        LOG("[kys] sizeof Role={} RoleSave={} Item={} Magic={} SubMapInfo={} Shop={} ItemList={}\n", (int)sizeof(Role), (int)sizeof(RoleSave), (int)sizeof(Item), (int)sizeof(Magic), (int)sizeof(SubMapInfo), (int)sizeof(Shop), (int)sizeof(ItemList));
        Save::getInstance()->load(0);
        LOG("[kys] after Save::load(0): free={} largest={}\n", kys_heap_free(), kys_heap_largest());
        std::string name;
#ifdef __EMSCRIPTEN__
        if (char* entered = readBrowserName(Save::getInstance()->getRole(0)->Name.c_str()))
        {
            name = entered;
            std::free(entered);
        }
#else
#ifdef ESP_PLATFORM
        auto input = std::make_shared<InputBox>("請輸入姓名：", 10);
        input->setInputPosition(43, 160);
#else
        auto input = std::make_shared<InputBox>("請輸入姓名：", 30);
        input->setInputPosition(350, 300);
#endif
        input->setActionButtons(true);
        input->setText(Save::getInstance()->getRole(0)->Name);
        input->run();
        LOG("[kys] after InputBox: free={} largest={}\n", kys_heap_free(), kys_heap_largest());
        if (input->getResult() >= 0)
        {
            name = input->getText();
        }
#endif
        if (!name.empty())
        {
            auto random_role = std::make_shared<RandomRole>();
            random_role->setRole(Save::getInstance()->getRole(0));
            random_role->setRoleName(name);
#ifdef ESP_PLATFORM
            int rr = random_role->runAtPosition(0, 0);
#else
            int rr = random_role->runAtPosition(300, 0);
#endif
            LOG("[kys] after RandomRole: {} free={} largest={}\n", rr, kys_heap_free(), kys_heap_largest());
            if (rr == 0)
            {
                Font::getInstance()->clearBuffer();   // adv_kys: free the status screen's glyph textures
                MainScene::getInstance()->setManPosition(Save::getInstance()->MainMapX, Save::getInstance()->MainMapY);
                MainScene::getInstance()->setTowards(1);
                int s = GameUtil::getInstance()->getInt("constant", "begin_scene", 70);
                int x = GameUtil::getInstance()->getInt("constant", "begin_sx", 19);
                int y = GameUtil::getInstance()->getInt("constant", "begin_sy", 20);
                LOG("[kys] before MainScene: free={} largest={}\n", kys_heap_free(), kys_heap_largest());
                MainScene::getInstance()->forceEnterSubScene(s, x, y, GameUtil::getInstance()->getInt("constant", "begin_event", -1));
                LOG("[kys] after enterSubScene: free={} largest={}\n", kys_heap_free(), kys_heap_largest());
                MainScene::getInstance()->run();
            }
        }
        title_hidden_ = false;
    }
    if (r == 1)
    {
        if (menu_load_->run() >= 0)
        {
            //Save::getInstance()->getRole(0)->MagicLevel[0] = 900;    //测试用
            title_hidden_ = true;
            TextureManager::getInstance()->unloadGroup("title");
            MainScene::getInstance()->run();
            title_hidden_ = false;
        }
    }
    if (r == 2)
    {
        setExit(true);
        GameUtil::quit();
    }
}

void TitleScene::onEntrance()
{
    Video v(Engine::getInstance()->getWindow());
    v.playVideo(GameUtil::PATH() + "movie/1.mp4");
    Audio::getInstance()->playMusic(16);
}
