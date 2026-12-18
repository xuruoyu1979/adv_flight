#include "UIRenderer.h"
#include "kys_heap.h"
#include "Font.h"
#include "GameUtil.h"
#include <algorithm>
#include <type_traits>
extern float g_ui_scale;

void UIRenderer::drawText(const std::string& text, int size, int x, int y, Color color, uint8_t alpha)
{
#ifdef ESP_PLATFORM
    // adv_kys: no deferred command queue on the small-RAM target - draw now
    // (PAL draws straight into the framebuffer). Coordinates are logical
    // 1280x720, converted to physical 240x135 here.
    extern float g_ui_scale;
    Font::getInstance()->renderTextPublic(text, std::max(1, int(size * g_ui_scale)), int(x * g_ui_scale), int(y * g_ui_scale), color, alpha);
    return;
#else
    commands_.emplace_back(TextCommand{ text, (int16_t)size, (int16_t)x, (int16_t)y, color, alpha });
#endif
}

void UIRenderer::fillColor(Color color, int x, int y, int w, int h, BlendMode blend)
{
#ifdef ESP_PLATFORM
    {
        bool prev = executing_;
        executing_ = true;
        Engine::getInstance()->fillColor(color, x, y, w, h, blend);
        executing_ = prev;
    }
    return;
#else
    commands_.emplace_back(FillCommand{ color, (int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h, blend });
#endif
}

void UIRenderer::drawTexture(TextureWarpper* texture, int x, int y,
    const TextureManager::RenderInfo& info, int w, int h)
{
    if (texture == nullptr)
    {
        return;
    }
#ifdef ESP_PLATFORM
    TextureManager::getInstance()->renderTextureDirect(texture, x, y, info, w, h);
    return;
#endif
    TextureExtra* ex = nullptr;
    if (!info.color_v.empty() || !info.brightness_v.empty())
    {
        ex = new TextureExtra();
        ex->color_v = info.color_v;
        ex->brightness_v = info.brightness_v;
    }
    commands_.emplace_back(TextureCommand{ texture, (int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h,
        info.c, info.alpha, info.white, (float)info.zoom_x, (float)info.zoom_y, (float)info.angle, ex });
}

void UIRenderer::drawTexture(Texture* texture, const Rect& rect, Color color)
{
    if (texture == nullptr)
    {
        return;
    }
#ifdef ESP_PLATFORM
    Engine::getInstance()->setColor(texture, color);
    Rect r = rect;
    Engine::getInstance()->renderTexture(texture, nullptr, &r);
    return;
#endif
    commands_.emplace_back(RawTextureCommand{ texture, rect, color });
}


void UIRenderer::execute()
{
#ifdef ESP_PLATFORM
    commands_.clear();
    return;
#endif
    executing_ = true;
    auto engine = Engine::getInstance();
    int px, py, pw, ph;
    engine->getPresentRect(px, py, pw, ph);
    int ui_w, ui_h;
    engine->getUISize(ui_w, ui_h);

    if (pw <= 0 || ph <= 0 || ui_w <= 0 || ui_h <= 0)
    {
        commands_.clear();
        executing_ = false;
        return;
    }

    // adv_kys: on ESP the UI space IS the physical screen (setUISize(240,135)),
    // so there is no scaling any more (PAL 1:1 model).
    float sx = g_ui_scale;
    float sy = g_ui_scale;

    for (auto& command : commands_)
    {
        std::visit([&](auto& draw)
        {
            using T = std::decay_t<decltype(draw)>;
            if constexpr (std::is_same_v<T, TextCommand>)
            {
                Font::getInstance()->renderText(draw.text, std::max(1, int(draw.size * sx)),
                    px + int(draw.x * sx), py + int(draw.y * sy), draw.color, draw.alpha);
            }
            else if constexpr (std::is_same_v<T, FillCommand>)
            {
                int w = draw.w < 0 ? pw : int(draw.w * sx);
                int h = draw.h < 0 ? ph : int(draw.h * sy);
                engine->fillColor(draw.color, px + int(draw.x * sx), py + int(draw.y * sy), w, h, draw.blend);
            }
            else if constexpr (std::is_same_v<T, TextureCommand>)
            {
                draw.texture->load();
                TextureManager::RenderInfo info;
                info.c = draw.c; info.alpha = draw.alpha; info.white = draw.white;
                info.zoom_x = draw.zoom_x * sx;
                info.zoom_y = draw.zoom_y * sy;
                info.angle = draw.angle;
                if (draw.extra) { info.color_v = draw.extra->color_v; info.brightness_v = draw.extra->brightness_v; delete draw.extra; draw.extra = nullptr; }
                int w = draw.w < 0 ? -1 : int(draw.w * sx);
                int h = draw.h < 0 ? -1 : int(draw.h * sy);
                int x = px + int((draw.x - draw.texture->dx) * sx) + draw.texture->dx;
                int y = py + int((draw.y - draw.texture->dy) * sy) + draw.texture->dy;
                TextureManager::getInstance()->renderTexture(draw.texture,
                    x, y, info, w, h);
            }
            else
            {
                Rect rect = {
                    px + int(draw.rect.x * sx),
                    py + int(draw.rect.y * sy),
                    int(draw.rect.w * sx),
                    int(draw.rect.h * sy)
                };
                engine->setColor(draw.texture, draw.color);
                engine->renderTexture(draw.texture, nullptr, &rect);
            }
        }, command);
    }

    commands_.clear();
    executing_ = false;
}
