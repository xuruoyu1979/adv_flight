#include "Application.h"
extern "C" { uint32_t kys_heap_free(void); uint32_t kys_heap_largest(void); }
#include "Audio.h"
#include "DayNightSystem.h"
#include "Engine.h"
#include "Event.h"
#include "Font.h"
#include "GameUtil.h"
#include "TextureManager.h"
#include "TitleScene.h"
#include "Types.h"
#include "UIKeyConfig.h"
#include <algorithm>

Application::Application()
{
}

Application::~Application()
{
}

int Application::run()
{
#ifdef __ANDROID__
    // 首次运行时将 assets/game.zip 解压到默认游戏目录，引擎初始化前完成。
    Engine::extractAssetsIfNeeded();
    GameUtil::selectAndroidGamePath();
#endif
    static constexpr int UI_WIDTH = 1280;
    static constexpr int UI_HEIGHT = 720;

    auto game = GameUtil::getInstance();
    renderer_ = game->getString("game", "renderer", "");
    title_ = game->getString("game", "title", "All Heroes in Kam Yung Stories");
    int fullscreen = game->getInt("game", "fullscreen", 0);

    auto engine = Engine::getInstance();
    // adv_kys: keep the legacy 1280x720 logical space for world/game code
    // (TILE_W etc.), but the main texture is the physical 240x135 framebuffer
    // and scenes draw straight into it (g_scale = 0.1875); no scene texture.
    engine->setUISize(UI_WIDTH, UI_HEIGHT);
    if (engine->init(nullptr, 0, 0, renderer_, fullscreen) != 0)
    {
        LOG("Engine initialization failed: {}\n", SDL_GetError());
        return 1;
    }
    LOG("[kys] after engine->init: free={} largest={}\n", kys_heap_free(), kys_heap_largest());
    engine->setWindowTitle(title_);
    engine->addEventWatch([](void*, EngineEvent* e) -> bool
        {
            if (e->type == EVENT_QUIT)
            {
                //退出游戏
                return false;
            }
            if (e->type == EVENT_DID_ENTER_BACKGROUND)
            {
                //暂停音频
                Audio::getInstance()->pauseMusic();
            }
            if (e->type == EVENT_DID_ENTER_FOREGROUND)
            {
                //恢复音频
                Audio::getInstance()->resumeMusic();
            }
            return true;
        },
        nullptr);

    //引擎初始化之后才能创建纹理
    int render_width = (std::max)(1, game->getInt("game", "render_width", UI_WIDTH));
    int render_height = (std::max)(1, game->getInt("game", "render_height", UI_HEIGHT));
    engine->createAssistTexture("scene", render_width, render_height);

    LOG("[kys] after scene tex: free={} largest={}\n", kys_heap_free(), kys_heap_largest());
    config();

    RunNode::addIntoDrawTop(DayNightSystem::getInstance());
    LOG("[kys] before TitleScene: free={} largest={}\n", kys_heap_free(), kys_heap_largest());
    auto s = std::make_shared<TitleScene>();    //开始界面
    s->run();

    return 0;
}

void Application::config()
{
    auto game = GameUtil::getInstance();
    //RunNode::setRefreshInterval(game->getReal("game", "refresh_interval", 16));
    Audio::getInstance()->setVolume(game->getInt("music", "volume", 50));
    Audio::getInstance()->setVolumeWav(game->getInt("music", "volumewav", 50));
    Event::getInstance()->setUseScript(game->getInt("game", "use_script", 1));
    Font::getInstance()->setStatMessage(game->getInt("game", "stat_font", 0));
    Font::getInstance()->setSimplified(game->getInt("game", "simplified_chinese", 1));
    TextureManager::getInstance()->setLoadFromPath(game->getInt("game", "png_from_path", 0));
    TextureManager::getInstance()->setLoadAll(game->getInt("game", "load_all_png", 0));
    UIKeyConfig::readFromString(game->getString("game", "key", ""));
    Scene::setKeyWalkDealy(game->getInt("game", "walk_speed", 20));
    RunNode::setUseVirtualStick(game->getInt("game", "use_virtual_stick", 0));
#ifdef ESP_PLATFORM
    // adv_kys: world scale on the 240x135 panel.  TILE_W = 96 logical /
    // TILE_H = 48 (scale 16/3) -> tile step exactly 18 x 9 screen px
    // (96*0.1875=18, 48*0.1875=9).
    // The smap70/head atlases are now embedded at their ORIGINAL pixel size
    // (36x18 ground / 31x31 table ...) instead of a pre-shrunk 0.75 copy:
    // tiles draw 1:1 (36x18 px, no resampling) -> crisp like the DOS original
    // (PAL embeds the original 320x200 indexed art the same way).
    // View: 240/18 = 13.3 columns, 135/9 = 15 rows.
    Scene::setTileScale(16.0 / 3.0);
    {
        extern float g_world_zoom;
        extern float g_world_dx_scale;
        g_world_zoom = 1.0f;   // atlas is 1:1 with the original art
        // dx/dy are art-pixel offsets -> subtract as screen pixels (dx/gs logical)
        g_world_dx_scale = 1.0f / 0.1875f;
    }
#else
    Scene::setTileScale(game->getInt("game", "tile_scale", 1));
#endif
#ifdef __ANDROID__
    RunNode::setUseVirtualStick(game->getInt("game", "use_virtual_stick", 1));
#endif
    RunNode ::setRenderMessage(game->getInt("game", "render_message", 0));
    Save::getInstance()->setZipSave(game->getInt("game", "zip_save", 1));

    Role::setMaxValue();
    Role::setLevelUpList();
    Item::setSpecialItems();
    LOG("[kys] after config: free={} largest={}\n", kys_heap_free(), kys_heap_largest());
}
