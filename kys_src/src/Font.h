#pragma once
#include "Engine.h"
#include "SimpleCC.h"
#include <map>
#include <cstdint>
#include <string>
#include <unordered_map>

class UIRenderer;

class Font
{
    friend class UIRenderer;

private:
    Font();

    std::string fontnamec_;
    std::string fontnamee_;

    int stat_message_ = 0;

    int simplified_ = 1;

    std::map<std::string, TTF_Font*> font_buffer_;    //缓存字体文件

    // adv_kys: bounded glyph texture cache (was an unbounded std::map of maps
    // that grew to tens of KB on the status screen)
    struct GlyphCacheEntry { uint32_t cp = 0; int size = 0; Texture* tex = nullptr; uint32_t age = 0; };
    static const int GLYPH_CACHE_SIZE = 24;
    GlyphCacheEntry glyph_cache_[GLYPH_CACHE_SIZE];
    uint32_t glyph_clock_ = 0;
    Texture* getGlyphTexture(uint32_t cp, int size);

    std::unordered_map<std::string, std::string> t2s_buffer_;    //缓存繁体转简体的结果

    SimpleCC cct2s_;

    int renderText(const std::string& text, int size, int x, int y, Color color, uint8_t alpha);
public:
    int renderTextPublic(const std::string& text, int size, int x, int y, Color color, uint8_t alpha) { return renderText(text, size, x, y, color, alpha); }
private:

public:
    static Font* getInstance()
    {
        static Font f;
        return &f;
    }
    static Rect getBoxRect(int textLen, int size, int x, int y);
    void setStatMessage(int s) { stat_message_ = s; }
    int draw(const std::string& text, int size, int x, int y, Color color = { 255, 255, 255, 255 }, uint8_t alpha = 255);
    void drawWithBox(const std::string& text, int size, int x, int y, Color color = { 255, 255, 255, 255 }, uint8_t alpha = 255, uint8_t alpha_box = 255);
    void executeDrawCalls();
    void clearBuffer();
    int getBufferSize();
    static int getTextDrawSize(const std::string& text);
    static float textScale() { return 1.0f; }   // adv_kys: physical 240x135 UI, no text scaling
    void setSimplified(int s) { simplified_ = s; }
    std::string T2S(const std::string& str) { return cct2s_.conv(str); }
};
