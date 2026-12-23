#include "Talk.h"
#include "Engine.h"
#include "Font.h"
#include "GameUtil.h"
#include "TextureManager.h"
#include <string>

// adv_kys: Cardputer ADV 240x135 screen. Logical UI space is 1280x720
// (g_scale = 0.1875 => 240x135 physical pixels). FONT10 glyphs are a fixed
// 10 physical px tall (advance 10px, 5px for ASCII), so a line is
// 10/0.1875 ≈ 53.3 logical units and the dialog box uses physical-pixel-sized
// coordinates converted to logical ones.

static constexpr int PHYS_W = 240;
static constexpr int PHYS_H = 135;
static constexpr int LINE_PHYS = 11;     // 10px glyph + 1px gap

void Talk::draw()
{
    if (content_.empty())
    {
        return;
    }
    // adv_kys: PAL-style dialog on the physical 240x135 screen. Coordinates
    // below are physical px; converted to logical (1280x720) for the drawing
    // layer, which maps logical -> physical with g_ui_scale.
    extern float g_ui_scale;
    const float gs = g_ui_scale > 0 ? g_ui_scale : 1.0f;
    auto L = [gs](int v) { return (int)std::lround(v / gs); };
    // adv_kys: 两个对话槽：talk_box_up_ (y_ == 0, 偶数 style / NPC)
    // 画在屏幕顶部；talk_box_down_ (y_ != 0, 奇数 style / 主角) 画在底部。
    // 之前两者都硬编码画在底部，导致 NPC 与主角对话重叠。
    const bool is_top = (y_ == 0);
    const int box_h = 3 * LINE_PHYS + 3;
    const int box_w = PHYS_W - 4;
    const int box_x = 2;
    const int box_y = is_top ? 2 : (PHYS_H - box_h - 2);
    x_ = L(box_x);
    // adv_kys: portrait on the side away from the text slot:
    //   NPC (top box):  portrait left,  text to its right
    //   main (bottom):  portrait right, text to its left
    const int head_size = 42;
    const int head_hx = is_top ? (box_x + 1) : (PHYS_W - head_size - 1);
    const int head_hy = is_top ? (box_y + 1) : (PHYS_H - head_size - 1);
    const bool has_head = head_id_ >= 0;
    const int x_text = is_top ? (box_x + 2 + (has_head ? head_size + 2 : 0)) : (box_x + 2);
    const int y_text = box_y + 1;
    Engine::getInstance()->fillColor({ 0, 0, 0, 150 }, L(box_x), L(box_y), L(box_w), L(box_h));
    if (has_head)
    {
        TextureManager::getInstance()->renderTexture("head", head_id_, L(head_hx), L(head_hy), {}, L(head_size), L(head_size));
    }
    int end_line = current_line_ + height_;
    if (end_line > line_count_) { end_line = line_count_; }
    for (int i = current_line_; i < end_line; i++)
    {
        int ly = y_text + (i - current_line_) * LINE_PHYS;
        Font::getInstance()->draw(content_lines_[i], 10, L(x_text), L(ly), { 255, 255, 255, 255 });
    }
    // paging marker (PAL has a small triangle when more pages follow)
    if (current_line_ + height_ < line_count_)
    {
        Engine::getInstance()->fillColor({ 255, 255, 255, 255 }, L(box_x + box_w - 8), L(box_y + box_h - 5), L(4), L(1));
        Engine::getInstance()->fillColor({ 255, 255, 255, 255 }, L(box_x + box_w - 7), L(box_y + box_h - 4), L(2), L(1));
        Engine::getInstance()->fillColor({ 255, 255, 255, 255 }, L(box_x + box_w - 6), L(box_y + box_h - 3), L(1), L(1));
    }
}

void Talk::onPressedOK()
{
    Engine::getInstance()->setInterValControllerPress(200);
    if (current_line_ + height_ >= line_count_)
    {
        setExit(true);
    }
    else
    {
        current_line_ += height_;
    }
    //e.type = BP_FIRSTEVENT;
    result_ = 0;
}

void Talk::onEntrance()
{
    // FONT10: a CJK glyph is 10 physical px wide = 53.3 logical units, an
    // ASCII glyph is ~5.3 logical units.  Wrap width leaves room for the
    // 42-px portrait on the speaker's side (left for NPC / top box, right
    // for the main character / bottom box).
    const bool is_top = (y_ == 0);
    const int head_reserve = (head_id_ >= 0) ? (42 + 4) : 0;
    (void)is_top;
    const int max_phys_w = PHYS_W - 6 - head_reserve;
    line_count_ = 0;
    current_line_ = 0;
    int i = 0;
    const int n = (int)content_.size();
    while (i < n)
    {
        int cur_phys = 0;
        int j = i;
        while (j < n)
        {
            uint8_t c = (uint8_t)content_[j];
            int adv;
            int step;
            if (c == '\n') { step = 1; adv = 0; }
            else if (c < 0x80) { step = 1; adv = 5; }
            else if (c >= 0xf0) { step = 4; adv = 10; }
            else if (c >= 0xe0) { step = 3; adv = 10; }
            else if (c >= 0xc0) { step = 2; adv = 10; }
            else { step = 1; adv = 5; }
            if (c == '\n')
            {
                j++;
                break;
            }
            if (cur_phys + adv > max_phys_w && j > i) { break; }
            cur_phys += adv;
            j += step;
            if (j > n) j = n;
        }
        std::string line = content_.substr(i, j - i);
        if (!line.empty() && line.back() == '\n') { line.pop_back(); }
        if (line_count_ < kMaxLines) content_lines_[line_count_++] = line;
        i = j;
    }
}
