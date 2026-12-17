#include "UIRenderer.h"
#include "kys_heap.h"
#include "Font.h"
#include "GameUtil.h"
#include <algorithm>
#include <type_traits>

void UIRenderer::drawText(const std::string& text, int size, int x, int y, Color color, uint8_t alpha)
{
    commands_.emplace_back(TextCommand{ text, (int16_t)size, (int16_t)x, (int16_t)y, color, alpha });
}

void UIRenderer::fillColor(Color color, int x, int y, int w, int h, BlendMode blend)
{
    commands_.emplace_back(FillCommand{ color, (int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h, blend });
}

void UIRenderer::drawTexture(TextureWarpper* texture, int x, int y,
    const TextureManager::RenderInfo& info, int w, int h)
{
    if (texture == nullptr)
    {
        return;
    }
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
    commands_.emplace_back(RawTextureCommand{ texture, rect, color });
}

void UIRenderer::execute()
{
    static int cnt = 0;
    ++cnt;
    if (cnt <= 3 || (cnt % 20) == 0) { extern double kys_ticks_ms(void); LOG("[kys] UIRenderer#{} commands={} free={} t={:.0f}\n", cnt, commands_.size(), kys_heap_free(), kys_ticks_ms()); }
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

    float sx = float(pw) / ui_w;
    float sy = float(ph) / ui_h;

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
