#include "Font.h"
#include "GameUtil.h"
#include "PotConv.h"
#include "TextureManager.h"
#include "UIRenderer.h"
#include <iostream>

Font::Font()
{
    fontnamec_ = GameUtil::PATH() + "font/chinese.ttf";
    fontnamee_ = GameUtil::PATH() + "font/chinese.ttf";
    cct2s_.init({ GameUtil::PATH() + "cc/TSPhrases.txt", GameUtil::PATH() + "cc/TSCharacters.txt" });
}

Rect Font::getBoxRect(int textLen, int size, int x, int y)
{
    Rect r;
    r.x = x - 10;
    r.y = y - 3;
    r.w = size * textLen / 2 + 20;
    r.h = size + 8;
    return r;
}

//此处仅接受utf8，将绘制调用加入延迟队列
//返回值为估算的行数
int Font::draw(const std::string& text, int size, int x, int y, Color color, uint8_t alpha)
{
    if (text.empty() || size <= 0 || alpha == 0)
    {
        return 0;
    }
    UIRenderer::getInstance()->drawText(text, size, x, y, color, alpha);

    int lines = 1;
    for (char c : text)
    {
        if (c == '\n') { lines++; }
    }
    return lines;
}

//实际执行渲染，在当前渲染目标上绘制文字
//size 为渲染目标像素尺寸，(x, y) 为渲染目标坐标
int Font::renderText(const std::string& text, int size, int x, int y, Color color, uint8_t alpha)
{
    if (text.empty() || size <= 0 || alpha == 0)
    {
        return 0;
    }
    int line = 1;
    int p = 0;
    color.a = alpha;
    std::string text1;
    int x0 = x;
    const std::string* textp = &text;
    if (simplified_)
    {
        text1 = t2s_buffer_[text];
        if (text1.empty())
        {
            text1 = cct2s_.conv(text);
            t2s_buffer_[text] = text1;
        }
        textp = &text1;
    }

    while (p < textp->size())
    {
        int w = size, h = size;
        uint32_t c = (uint8_t)textp->data()[p];
        p++;
        if (c == '\n')
        {
            y += h;
            x = x0;
            line++;
            continue;
        }
        // adv_kys: proper UTF-8 decoding (the original formula produced
        // values like 0x8babe8 which never matched a glyph codepoint).
        if (c >= 0xf0 && p + 2 < (int)textp->size())
        {
            c = ((c & 0x07) << 18) | (((uint8_t)textp->data()[p] & 0x3f) << 12)
                | (((uint8_t)textp->data()[p + 1] & 0x3f) << 6) | ((uint8_t)textp->data()[p + 2] & 0x3f);
            p += 3;
        }
        else if (c >= 0xe0 && p + 1 < (int)textp->size())
        {
            c = ((c & 0x0f) << 12) | (((uint8_t)textp->data()[p] & 0x3f) << 6) | ((uint8_t)textp->data()[p + 1] & 0x3f);
            p += 2;
        }
        else if (c >= 0xc0 && p < (int)textp->size())
        {
            c = ((c & 0x1f) << 6) | ((uint8_t)textp->data()[p] & 0x3f);
            p++;
        }
        auto tex = getGlyphTexture(c, size);
        if (!tex)
        {
            continue;
        }

        int x1 = x;
        int y1 = y;
        if (c < 128)
        {
            w = size / 2;
            int native_w, native_h;
            Engine::getInstance()->getTextureSize(tex, native_w, native_h);
            int draw_w = (std::min)(native_w, w);
            x1 += (w - draw_w) / 2;
            y1 = y + 4;
            if (c > ' ')
            {
                Engine::getInstance()->setColor(tex, { uint8_t(color.r / 10), uint8_t(color.g / 10), uint8_t(color.b / 10), color.a });
                Engine::getInstance()->renderTexture(tex, x1 + 1, y1, draw_w, size);
                Engine::getInstance()->setColor(tex, color);
                Engine::getInstance()->renderTexture(tex, x1, y1, draw_w, size);
            }
        }
        else
        {
            if (c > ' ')
            {
                Engine::getInstance()->setColor(tex, { uint8_t(color.r / 10), uint8_t(color.g / 10), uint8_t(color.b / 10), color.a });
                Engine::getInstance()->renderTexture(tex, x1 + 1, y1, -1, -1);
                Engine::getInstance()->setColor(tex, color);
                Engine::getInstance()->renderTexture(tex, x1, y1, -1, -1);
            }
        }
        x += w;
    }
    return line;
}

//将延迟队列中的文字绘制调用执行到窗口帧缓冲（已无缩放），保证字体清晰
//应在 renderMainTextureToWindow() 之后、renderPresent() 之前调用
void Font::executeDrawCalls()
{
    UIRenderer::getInstance()->execute();
}

void Font::drawWithBox(const std::string& text, int size, int x, int y, Color color, uint8_t alpha, uint8_t alpha_box)
{
    auto r = getBoxRect(getTextDrawSize(text), (int)(size * textScale()), x, y);
    // adv_kys: title/126 is a full-screen 240x135 RGBA panel (97 KB) - too big
    // to keep in RAM; draw a light paper-coloured box instead (the default
    // text colour is dark, so the box has to be light).
    UIRenderer::getInstance()->fillColor({ 224, 208, 160, alpha_box }, r.x, r.y, r.w, r.h);
    draw(text, size, x, y, color, alpha);
}

void Font::clearBuffer()
{
    for (auto& e : glyph_cache_)
    {
        if (e.tex)
        {
            Engine::getInstance()->destroyTexture(e.tex);
            e.tex = nullptr;
        }
        e.cp = 0;
        e.size = 0;
        e.age = 0;
    }
}

int Font::getBufferSize()
{
    int sum = 0;
    for (auto& e : glyph_cache_) { if (e.tex) { sum++; } }
    return sum;
}

Texture* Font::getGlyphTexture(uint32_t c, int size)
{
    for (auto& e : glyph_cache_)
    {
        if (e.tex && e.cp == c && e.size == size) { e.age = ++glyph_clock_; return e.tex; }
    }
    // find a free or oldest slot
    GlyphCacheEntry* slot = nullptr;
    for (auto& e : glyph_cache_) { if (!e.tex) { slot = &e; break; } }
    if (!slot)
    {
        slot = &glyph_cache_[0];
        for (auto& e : glyph_cache_) { if (e.age < slot->age) { slot = &e; } }
        Engine::getInstance()->destroyTexture(slot->tex);
        slot->tex = nullptr;
    }
    std::string s;
    if (c < 0x80) { s.push_back((char)c); }
    else if (c < 0x800) { s.push_back((char)(0xc0 | (c >> 6))); s.push_back((char)(0x80 | (c & 0x3f))); }
    else if (c < 0x10000) { s.push_back((char)(0xe0 | (c >> 12))); s.push_back((char)(0x80 | ((c >> 6) & 0x3f))); s.push_back((char)(0x80 | (c & 0x3f))); }
    else { s.push_back((char)(0xf0 | (c >> 18))); s.push_back((char)(0x80 | ((c >> 12) & 0x3f))); s.push_back((char)(0x80 | ((c >> 6) & 0x3f))); s.push_back((char)(0x80 | (c & 0x3f))); }
    auto fontname = (c < 128) ? fontnamee_ : fontnamec_;
    auto key = fontname + std::to_string(size);
    auto ttf_font = font_buffer_[key];
    if (!ttf_font)
    {
        ttf_font = TTF_OpenFont(fontname.c_str(), size);
        if (!ttf_font)
        {
            LOG("Failed to load font {}, size {}\n", fontname, size);
            return nullptr;
        }
        font_buffer_[key] = ttf_font;
    }
    slot->cp = c; slot->size = size; slot->age = ++glyph_clock_;
    slot->tex = Engine::getInstance()->createTextTexture(ttf_font, s, { 255, 255, 255, 255 });
    return slot->tex;
}

int Font::getTextDrawSize(const std::string& text)
{
    int len = 0;
    for (int i = 0; i < text.size();)
    {
        uint8_t v = text[i];
        if (v < 0x80)
        {
            len++;
            i++;
        }
        else if (v >= 0xc0 && v < 0xe0)
        {
            len++;
            i += 2;
        }
        else if (v >= 0xe0 && v < 0xf0)
        {
            len += 2;
            i += 3;
        }
        else if (v >= 0xf0 && v < 0xf8)
        {
            len += 2;
            i += 4;
        }
        else
        {
            //不应出现在这里的字符，跳过避免死循环
            i++;
        }
    }
    return len;
}
