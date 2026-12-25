#include "MainScene.h"
const uint8_t* MainMapData::s_tex_index = nullptr;
const uint8_t* MainMapData::s_tex_data = nullptr;
uint32_t MainMapData::s_tex_count = 0;
const uint8_t* MainMapData::s_tex_off = nullptr;

#include "kys_heap.h"
#include "Console.h"
#include "DayNightSystem.h"
#include "Fade.h"
#include "Font.h"
#include "GameUtil.h"
#include "GrpIdxFile.h"
#include "MainScenePaper.h"
#include "Random.h"
#include "Save.h"
#include "SubScene.h"
#include "TextureManager.h"
#include "UI.h"
#include "UISave.h"
#include "Weather.h"
#include <algorithm>
#include <cmath>

MainScene::MainScene()
{
    full_window_ = 1;
    COORD_COUNT = MAINMAP_COORD_COUNT;

    if (!data_readed_)
    {
        mapdata_.open(GameUtil::PATH() + "resource/");
    }
    data_readed_ = true;

    cloud_group_ = std::make_shared<CloudGroup>();
    cloud_group_->init(8, COORD_COUNT * TILE_W * 2, COORD_COUNT * TILE_H * 2);
    addChild(cloud_group_);
    //getEntrance();
    addChild(Weather::getInstance());
}

MainScene::~MainScene()
{
}

std::shared_ptr<MainScene> MainScene::getInstance()
{
    static std::shared_ptr<MainScene> ms = []() -> std::shared_ptr<MainScene>
    {
        //{
        //    LOG("Main scene mode: Paper\n");
        //    return std::make_shared<MainScenePaper>();
        //}
        //LOG("Main scene mode: Normal\n");
        return std::make_shared<MainScene>();
    }();
    return ms;
}

TextureWarpper* MainScene::mmapTex(int layer, int x, int y)
{
    int p = mapdata_.pic(layer, x, y);
    if (p <= 0) return nullptr;
    return TextureManager::getInstance()->getTexture("mmap", p);
}

void MainScene::draw()
{
    Color ambient_color{ 255, 255, 255, 255 };
    Engine::getInstance()->setRenderTarget("scene");

    struct DrawInfo
    {
        int index;
        TextureWarpper* tex;
        Point p;
        int mmap_id = -1;   // adv_kys: ESP - flash mmap tile id (tex unused)
    };

    //Timer t1;
    //std::map<int, DrawInfo> map;
    // adv_kys: grow on demand instead of reserving 1500*20 = 30 KB up front.
    // The first MainScene::draw happens when leaving the first sub-scene; at
    // that point the heap can be as low as ~10 KB (audio resident), so the
    // fixed 30 KB allocation aborted with OOM.
    static std::vector<DrawInfo> building_vec;
    building_vec.clear();
    if (building_vec.capacity() < 32) building_vec.reserve(32);
    int building_count = 0;
    //TextureManager::getInstance()->renderTexture("mmap", 0, 0, 0);
    Engine::getInstance()->fillColor({ 0, 0, 0, 255 }, 0, 0, -1, -1);

    //新的画地面方法
#ifdef ESP_PLATFORM
    // adv_kys: skip the "temp" whole-ground pre-render pass on the small-RAM
    // target (its 240x135 target costs 32 KB mid-frame; draw ground tiles
    // directly instead).
    if (false)
#else
    if (TextureManager::getInstance()->getTextureGroup("mmap-earth")->getTextureCount() > 0)
#endif
    {
        const int earth_size = TILE_W * 480 * 2;
        auto pe = getWalkingPositionOnRender(0, 0);
        int earth_x = pe.x - earth_size / 2;
        int earth_y = pe.y - TILE_H * 2 + 1;
        int view_w, view_h;
        Engine::getInstance()->getAssistTextureSize("scene", view_w, view_h);
        Engine::getInstance()->createAssistTexture("temp", view_w, view_h);
        Engine::getInstance()->setRenderTarget("temp");
        for (int i = 0; i < 8; i++)
        {
            for (int j = 0; j < 8; j++)
            {
                int x = i * earth_size / 8 + earth_x;
                int y = j * earth_size / 8 / 2 + earth_y;
                int w = earth_size / 8;
                int h = earth_size / 8 / 2;
                if (x > view_w || y > view_h || x + w < 0 || y + h < 0)
                {
                    continue;
                }
                TextureManager::getInstance()->renderTexture("mmap-earth", i + j * 8, i * earth_size / 8 + earth_x, j * earth_size / 8 / 2 + earth_y);
            }
        }
        Engine::getInstance()->setRenderTarget("scene");
        std::vector<float> brightness_v(4, 0);
        brightness_v[0] = 0.5f;
        brightness_v[2] = 0;
        std::vector<Color> color_v(4, ambient_color);
        auto temp_texture = Engine::getInstance()->getTexture("temp");
        Rect r = { 0, 0, view_w, view_h };
        Engine::getInstance()->renderTextureLight(temp_texture, nullptr, &r, color_v, brightness_v);
    }

    //下面的15是下方较高贴图的余量，其余场景同
    for (int sum = -view_sum_region_; sum <= view_sum_region_ + 15; sum++)
    {
        for (int i = -view_width_region_; i <= view_width_region_; i++)
        {
            int ix = man_x_ + i + (sum / 2);
            int iy = man_y_ - i + (sum - sum / 2);
            auto p = getWalkingPositionOnRender(ix, iy);
            p.x += x_;
            p.y += y_;
            //auto p = getMapPoint(ix, iy, *_Mx, *_My);
            if (!isOutLine(ix, iy))
            {
                //共分3层，地面，表面，建筑，主角包括在建筑中
#ifdef ESP_PLATFORM
                // adv_kys: ground layers are drawn per-tile (see the "temp" pass
                // being disabled above): skip the mmap-earth group probe, the
                // group isn't used on this target.
                if (true)
#else
                if (TextureManager::getInstance()->getTextureGroup("mmap-earth")->getTextureCount() == 0)
#endif
                {
#ifdef ESP_PLATFORM
                    // adv_kys: draw straight from the flash data partition (zero RAM)
                    {
                        int id = mapdata_.pic(0, ix, iy);
                        if (id > 0) TextureManager::getInstance()->renderMmapTile(id, p.x, p.y, false);
                        id = mapdata_.pic(1, ix, iy);
                        if (id > 0) TextureManager::getInstance()->renderMmapTile(id, p.x, p.y, false);
                    }
#else
                    //调试模式下不画出地面，图的数量太多占用CPU很大--取消
                    if (auto* et = mmapTex(0, ix, iy))
                    {
                        TextureManager::getInstance()->renderTexture(et, p.x, p.y, { ambient_color });
                    }
                    if (auto* st = mmapTex(1, ix, iy))
                    {
                        TextureManager::getInstance()->renderTexture(st, p.x, p.y, { ambient_color });
                    }
#endif
                }
#ifdef ESP_PLATFORM
                {
                    int bid = mapdata_.pic(2, ix, iy);
                    if (bid > 0)
                    {
                        int w = 0, h = 0, dy = 0;
                        TextureManager::getInstance()->mmapTileSize(bid, w, h, dy);
                        if (w > 0)
                        {
                            int c = ((ix + iy) - (w + TILE_W * 2 - 1) / (TILE_W * 2) - (dy - h + 1) / (TILE_H / 2)) * 1024 + ix;
                            DrawInfo di = { 2 * c + 1, nullptr, p };
                            di.mmap_id = bid;
                            if (building_count < (int)building_vec.size()) building_vec[building_count] = di; else building_vec.push_back(di);
                            building_count++;
                        }
                    }
                }
#else
                if (auto* btex = mmapTex(2, ix, iy))
                {
                    //根据图片的宽度计算图的中点, 为避免出现小数, 实际是中点坐标的2倍
                    //次要排序依据是y坐标
                    //直接设置z轴
                    auto tex = btex;
                    auto w = tex->w;
                    auto h = tex->h;
                    auto dy = tex->dy;
                    int c = ((ix + iy) - (w + TILE_W * 2 - 1) / (TILE_W * 2) - (dy - h + 1) / (TILE_H / 2)) * 1024 + ix;
                    //map[2 * c + 1] = { 2*c+1, t, p };
                    { if (building_count < (int)building_vec.size()) building_vec[building_count] = { 2 * c + 1, tex, p }; else building_vec.push_back({ 2 * c + 1, tex, p }); building_count++; }
                }
#endif
                if (ix == man_x_ && iy == man_y_)
                {
                    if (isWater(man_x_, man_y_))
                    {
                        man_pic_ = SHIP_PIC_0 + Scene::towards_ * SHIP_PIC_COUNT + step_;
                    }
                    else
                    {
                        man_pic_ = MAN_PIC_0 + Scene::towards_ * MAN_PIC_COUNT + step_;    //每个方向的第一张是静止图
                        if (rest_time_ >= BEGIN_REST_TIME)
                        {
                            man_pic_ = REST_PIC_0 + Scene::towards_ * REST_PIC_COUNT + (rest_time_ - BEGIN_REST_TIME) / REST_INTERVAL % REST_PIC_COUNT;
                        }
                    }
                    double visual_x = ix + (walking_ ? (walk_to_.x - ix) * walk_progress_ : 0);
                    double visual_y = iy + (walking_ ? (walk_to_.y - iy) * walk_progress_ : 0);
                    int c = int(std::lround(2 * (1024 * (visual_x + visual_y) + visual_x)));
                    auto man_p = getPositionOnRender(ix, iy, man_x_, man_y_);
                    man_p.x += x_;
                    man_p.y += y_;
#ifdef ESP_PLATFORM
                    { DrawInfo di = { c, nullptr, man_p }; di.mmap_id = man_pic_; if (building_count < (int)building_vec.size()) building_vec[building_count] = di; else building_vec.push_back(di); building_count++; }
#else
                    { if (building_count < (int)building_vec.size()) building_vec[building_count] = { c, TextureManager::getInstance()->getTexture("mmap", man_pic_), man_p }; else building_vec.push_back({ c, TextureManager::getInstance()->getTexture("mmap", man_pic_), man_p }); building_count++; }
#endif
                }
            }
        }
    }
    //for (auto i = map.begin(); i != map.end(); i++)
    //{
    //    TextureManager::getInstance()->renderTexture("mmap", i->second.i, i->second.p.x, i->second.p.y);
    //}

    auto sort_building = [](DrawInfo& d1, DrawInfo& d2)
    {
        return d1.index < d2.index;
    };
    std::sort(building_vec.begin(), building_vec.begin() + building_count, sort_building);
    for (int i = 0; i < building_count; i++)
    {
        auto& d = building_vec[i];
#ifdef ESP_PLATFORM
        if (d.mmap_id > 0) { TextureManager::getInstance()->renderMmapTile(d.mmap_id, d.p.x, d.p.y, true); continue; }
#endif
        std::vector<float> brightness_v(4, 0);
        brightness_v[0] = 1.0f;
        brightness_v[2] = 0;
        TextureManager::getInstance()->renderTexture(d.tex, d.p.x, d.p.y,
            { ambient_color, 255, 1, 1, 0, 0, std::vector<Color>(4, ambient_color), brightness_v });
    }
#ifndef ESP_PLATFORM
    auto p = getWalkingPositionOnRender(cursor_x_, cursor_y_);
    TextureManager::getInstance()->renderTexture("mmap", 1, p.x, p.y, { { 255, 255, 255, 255 }, 128 });
#endif

    //LOG("%d buildings in %g s.\n", building_count, t1.getElapsedTime());
    //Engine::getInstance()->setColor(Engine::getInstance()->getTexture(), { 227, 207, 87, 255 });
    renderLanternScene({ render_center_x_ + x_, render_center_y_ + y_ - TILE_H * 3 });
}

void MainScene::backRun()
{
    rest_time_++;    //只要出现走动，rest_time就会清零
    //云的贴图
    auto offset = walking_ ? getWalkOffset() : Point{ 0, 0 };
    view_cloud_ = cloud_group_->setPositionOnScreen(man_x_, man_y_, render_center_x_ + offset.x, render_center_y_ + offset.y);

    Weather::getInstance()->setWeather(inNorth(), view_cloud_);
}

bool MainScene::handleFrameStart()
{
    if (!updateWalking() || !checkEntrance(man_x_, man_y_)) { return false; }
    total_step_ = 0;
    return true;
}

void MainScene::updateFrame()
{
    auto engine = Engine::getInstance();
    if (!walking_ && way_que_.empty() && mouse_event_x_ >= 0 && mouse_event_y_ >= 0)
    {
        auto target = Point{ mouse_event_x_, mouse_event_y_ };
        setMouseEventPoint(-1, -1);
        if (calDistance(man_x_, man_y_, target.x, target.y) == 1)
        {
            towards_ = calTowards(man_x_, man_y_, target.x, target.y);
            checkEntrance(target.x, target.y);
        }
        walk_next_started_ = -1;
    }
    //强制进入，通常用于开始
    if (force_submap_ >= 0)
    {
        stopWalking();
        setVisible(true);
        mapdata_.close();   // adv_kys: free the main-map cache while inside a sub scene
        LOG("[kys] after mapdata close: free={} largest={}\n", kys_heap_free(), kys_heap_largest());
        {
            // adv_kys: reclaim the title/head texture groups (used by the RandomRole screen)
            TextureManager::getInstance()->unloadGroup("title");
            TextureManager::getInstance()->unloadGroup("head");
            LOG("[kys] after unload title/head: free={} largest={}\n", kys_heap_free(), kys_heap_largest());
        }
        {
        auto sub_map = std::make_shared<SubScene>(force_submap_);
        sub_map->setManViewPosition(force_submap_x_, force_submap_y_);
        sub_map->setTowards(towards_);
        sub_map->setForceBeginEvent(force_event_);
        sub_map->run();
        towards_ = sub_map->towards_;
        }
        mapdata_.open(GameUtil::PATH() + "resource/");
        //Fade::fadeIn(8);
        force_submap_ = -1;
        force_event_ = -1;
    }

    if (engine->gameControllerGetButton(GAMEPAD_BUTTON_START)) { openGameMenu(); }

    //LOG("{} {} {}\n",current_frame_, Engine::getTicks(), Timer::getNowAsString());
    int x = man_x_, y = man_y_;
    if (!walking_ && (walkingDuration() || engine->getTicks() - pre_pressed_ticks_ > key_walk_delay_))
    {
        //键盘走路部分，检测4个方向键
        pre_pressed_ticks_ = engine->getTicks();
        auto pressed = heldWalkKey();

        if (pressed)
        {
            way_que_.clear();
            setMouseEventPoint(-1, -1);
            //注意，中间空出几个步数是为了可以单步行动，子场景同
            if (walkingDuration() || total_step_ < 1 || total_step_ >= first_step_delay_)
            {
                changeTowardsByKey(pressed);
                getTowardsPosition(man_x_, man_y_, towards_, &x, &y);
                tryWalk(x, y);
            }
            total_step_++;
        }
        else
        {
            if (rest_time_ > 2) { total_step_ = 0; }    //虚拟按键中间可能出现空白帧，此处减少清空的情况，为了第一步可以不连续
        }

        if (pressed && !walking_ && checkEntrance(x, y))
        {
            way_que_.clear();
            total_step_ = 0;
        }

        if (!way_que_.empty())
        {
            Point p = way_que_.back();
            x = p.x;
            y = p.y;
            auto tw = calTowards(man_x_, man_y_, x, y);
            if (tw != Towards_None)
            {
                towards_ = tw;
            }
            tryWalk(x, y);
            way_que_.pop_back();
            if (!walking_ && way_que_.empty() && mouse_event_x_ >= 0 && mouse_event_y_ >= 0)
            {
                towards_ = calTowards(man_x_, man_y_, mouse_event_x_, mouse_event_y_);
                if (checkEntrance(mouse_event_x_, mouse_event_y_))
                {
                    way_que_.clear();
                    setMouseEventPoint(-1, -1);
                }
            }
        }
    }
    if (!walking_) { walk_next_started_ = -1; }
}

void MainScene::dealEvent(EngineEvent& e)
{
    // Tab激活控制台
    if (e.type == EVENT_KEY_UP && e.key.key == K_TAB
        || (e.type == EVENT_GAMEPAD_BUTTON_UP && e.gbutton.button == GAMEPAD_BUTTON_BACK))
    {
        stopWalking();
        Console c;
    }
    if ((e.type == EVENT_KEY_UP && e.key.key == K_ESCAPE)
        || (e.type == EVENT_MOUSE_BUTTON_UP && e.button.button == BUTTON_RIGHT))
    {
        openGameMenu();
    }

    int cursor_mx, cursor_my;
    Engine::getInstance()->getMouseStateInStartWindow(cursor_mx, cursor_my);
    auto cursor = getWalkingMousePosition(cursor_mx, cursor_my);
    cursor_x_ = cursor.x;
    cursor_y_ = cursor.y;

    //鼠标寻路
    if (e.type == EVENT_MOUSE_BUTTON_UP && e.button.button == BUTTON_LEFT)
    {
        setMouseEventPoint(-1, -1);
        int mx, my;
        Engine::getInstance()->getMouseStateInStartWindow(mx, my);
        Point p = getWalkingMousePosition(mx, my);
        int x = walking_ ? walk_to_.x : man_x_;
        int y = walking_ ? walk_to_.y : man_y_;
        way_que_.clear();
        if (canWalk(p.x, p.y) /* && !isOutScreen(p.x, p.y)*/)
        {
            FindWay(x, y, p.x, p.y);
        }
        //如果是建筑，在此建筑的附近试图查找入口
        if (isBuilding(p.x, p.y))
        {
            int buiding_x = mapdata_.bx(p.x, p.y);
            int buiding_y = mapdata_.by(p.x, p.y);
            bool found_entrance = false;
            for (int ix = buiding_x + 1; ix > buiding_x - 9; ix--)
            {
                for (int iy = buiding_y + 1; iy > buiding_y - 9; iy--)
                {
                    if (mapdata_.bx(ix, iy) == buiding_x && mapdata_.by(ix, iy) == buiding_y && checkEntrance(ix, iy, true))
                    {
                        p.x = ix;
                        p.y = iy;    //p的值变化了
                        found_entrance = true;
                        break;
                    }
                }
                if (found_entrance)
                {
                    break;
                }
            }
            if (found_entrance)
            {
                //在入口四周查找一个可以走到的地方
                std::vector<Point> ps;
                if (canWalk(p.x - 1, p.y))
                {
                    ps.push_back({ p.x - 1, p.y });
                }
                if (canWalk(p.x + 1, p.y))
                {
                    ps.push_back({ p.x + 1, p.y });
                }
                if (canWalk(p.x, p.y - 1))
                {
                    ps.push_back({ p.x, p.y - 1 });
                }
                if (canWalk(p.x, p.y + 1))
                {
                    ps.push_back({ p.x, p.y + 1 });
                }
                if (!ps.empty())
                {
                    RandomDouble r;
                    int i = r.rand_int(ps.size());
                    FindWay(x, y, ps[i].x, ps[i].y);
                    setMouseEventPoint(p.x, p.y);
                }
            }
        }
    }
}

void MainScene::stopWalking()
{
    cancelWalking();
    way_que_.clear();
    setMouseEventPoint(-1, -1);
}

void MainScene::openGameMenu()
{
    stopWalking();
    UI::getInstance()->run();
}

void MainScene::onEntrance()
{
    calViewRegion();
    //if (force_submap_ >= 0)
    //{
    //    forceEnterSubScene(force_submap_, force_submap_x_, force_submap_y_);
    //}
    //一大块地面的纹理
    //earth_texture = Engine::getInstance()->createRenderedTexture(COORD_COUNT * TILE_W * 2, COORD_COUNT * TILE_H * 2);
}

void MainScene::onExit()
{
}

void MainScene::onPressedCancel()
{
}

void MainScene::tryWalk(int x, int y)
{
    if (walking_) { return; }
    if (canWalk(x, y))
    {
        if (!beginWalking(x, y, man_x_, man_y_))
        {
            setManPosition(x, y);
        }
    }
    step_++;
    if (isWater(man_x_, man_y_))
    {
        step_ = step_ % SHIP_PIC_COUNT;
    }
    else
    {
        if (step_ >= MAN_PIC_COUNT)
        {
            step_ = 1;
        }
    }
    rest_time_ = 0;
}

void MainScene::setEntrance()
{
}

bool MainScene::isBuilding(int x, int y)
{
    if (isOutLine(x, y))
    {
        return false;
    }
    int bx = mapdata_.bx(x, y), by = mapdata_.by(x, y);
    return mapdata_.pic(MainMapData::BUILDING, bx, by) > 0;
}

int MainScene::isWater(int x, int y)
{
    int p = mapdata_.pic(MainMapData::EARTH, x, y);
    return (p == 419) || (p >= 306 && p <= 335) || (p >= 179 && p <= 181) || (p >= 253 && p <= 335) || (p >= 508 && p <= 511);
}

bool MainScene::isOutScreen(int x, int y)
{
    return (abs(man_x_ - x) >= 2 * view_width_region_ || abs(man_y_ - y) >= view_sum_region_);
}

bool MainScene::canWalk(int x, int y)
{
    //这里不需要加，实际上入口都是无法走到的
    if (isOutLine(x, y) || isBuilding(x, y))    // || isWater(x, y))
    {
        return false;
    }
    else
    {
        return true;
    }
}

bool MainScene::checkEntrance(int x, int y, bool only_check /*= false*/)
{
    for (int i = 0; i < Save::getInstance()->getSubMapInfos().size(); i++)
    {
        auto s = Save::getInstance()->getSubMapInfo(i);
        if (x == s->MainEntranceX1 && y == s->MainEntranceY1 || x == s->MainEntranceX2 && y == s->MainEntranceY2)
        {
            bool can_enter = false;
            if (s->EntranceCondition == 0)
            {
                can_enter = true;
            }
            else if (s->EntranceCondition == 2)
            {
                //注意进入条件2的设定
                for (auto r : Save::getInstance()->Team)
                {
                    if (Save::getInstance()->getRole(r)->Speed >= 70)
                    {
                        can_enter = true;
                        break;
                    }
                }
            }
            if (only_check)
            {
                return true;
            }
            if (can_enter)
            {
                stopWalking();
                UISave::autoSave();
                //这里看起来要主动多画一帧，待修
                drawAndPresent();
                mapdata_.close();
                {
                auto sub_map = std::make_shared<SubScene>(i);
                sub_map->setManViewPosition(s->EntranceX, s->EntranceY);
                sub_map->run();
                towards_ = sub_map->towards_;
                }
                mapdata_.open(GameUtil::PATH() + "resource/");
                //Fade::fadeIn(8);
                return true;
            }
        }
    }
    return false;
}

void MainScene::forceEnterSubScene(int submap_id, int x, int y, int event)
{
    force_submap_ = submap_id;
    if (x >= 0)
    {
        force_submap_x_ = x;
    }
    if (y >= 0)
    {
        force_submap_y_ = y;
    }
    force_event_ = event;
    setVisible(false);
}
