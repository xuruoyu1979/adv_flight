#pragma once
#include "RunNode.h"
#include <string>
#include <vector>

class Talk : public RunNode
{
public:
    Talk() { }
    Talk(std::string c, int h = -1) : Talk()
    {
        setContent(c);
        setHeadID(h);
    }
    virtual ~Talk() { }

    virtual void draw() override;
    //virtual void dealEvent(BP_Event& e) override;
    virtual void onPressedOK() override;

private:
    std::string content_;
    int head_id_ = -1;
    int head_style_ = 0;
    int current_line_ = 0;
    int line_count() const { return line_count_; }
    int width_ = 40;
    const int height_ = 3;    //每页行数 (adv_kys: 3 lines on 240x135)
    static constexpr int kMaxLines = 64;
    std::string content_lines_[kMaxLines];
    int line_count_ = 0;

public:
    void setContent(std::string c) { content_ = c; }
    const std::string& getContent() const { return content_; }
    void setHeadID(int h) { head_id_ = h; }
    void setHeadStyle(int s) { head_style_ = s; }
    virtual void onEntrance() override;

    DEFAULT_CANCEL_EXIT;
};
