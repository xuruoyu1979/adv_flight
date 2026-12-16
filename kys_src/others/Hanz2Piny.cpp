// last modified

#include "Hanz2Piny.h"
#include <fstream>
#include <iostream>
#include <iterator>

using std::cerr;
using std::endl;
using std::ifstream;
using std::istream_iterator;
using std::pair;
using std::string;
using std::vector;

Hanz2Piny::Hanz2Piny()
{
}

// 只处理 unicode 在 [0X4E00, 0X9FA5] 间的汉字，检查是否在此区间。
bool Hanz2Piny::isHanziUnicode(const Unicode unicode) const
{
    return ((begin_hanzi_unicode_ <= unicode) && (unicode <= end_hanzi_unicode_));
}

// 基于 unicode 查找对应汉字的拼音，若为多音字则可能返回多个拼音
vector<string>
Hanz2Piny::toPinyinFromUnicode(const Unicode hanzi_unicode, const bool with_tone) const
{
    // adv_kys: pinyin table removed (84 KB); fall back to the character itself.
    (void)hanzi_unicode; (void)with_tone;
    return vector<string>();
}

bool Hanz2Piny::isUtf8(const string& s) const
{
    bool IsUTF8 = true;
    unsigned char* start = (unsigned char*)s.c_str();
    unsigned char* end = (unsigned char*)s.c_str() + s.size();
    while (start < end)
    {
        if (*start < 0x80)    // (10000000): 值小于0x80的为ASCII字符
        {
            start++;
        }
        else if (*start < (0xC0))    // (11000000): 值介于0x80与0xC0之间的为无效UTF-8字符
        {
            IsUTF8 = false;
            break;
        }
        else if (*start < (0xE0))    // (11100000): 此范围内为2字节UTF-8字符
        {
            if (start >= end - 1)
            {
                break;
            }
            if ((start[1] & (0xC0)) != 0x80)
            {
                IsUTF8 = false;
                break;
            }
            start += 2;
        }
        else if (*start < (0xF0))    // (11110000): 此范围内为3字节UTF-8字符
        {
            if (start >= end - 2)
            {
                break;
            }
            if ((start[1] & (0xC0)) != 0x80 || (start[2] & (0xC0)) != 0x80)
            {
                IsUTF8 = false;
                break;
            }
            start += 3;
        }
        else
        {
            IsUTF8 = false;
            break;
        }
    }
    return IsUTF8;
}

int Hanz2Piny::guess_utf8_char_length(const std::string& s, const int pos) const
{
    if (pos < 0 || pos >= static_cast<int>(s.size()))
    {
        return 0;    // 无效位置
    }
    unsigned char c = static_cast<unsigned char>(s[pos]);
    if (c < 0x80)
    {
        return 1;    // ASCII 字符
    }
    else if ((c & 0xE0) == 0xC0)
    {
        return 2;    // 2 字节 UTF-8 字符
    }
    else if ((c & 0xF0) == 0xE0)
    {
        return 3;    // 3 字节 UTF-8 字符
    }
    else if ((c & 0xF8) == 0xF0)
    {
        return 4;    // 4 字节 UTF-8 字符
    }
    return 1;    // 默认返回 1，表示可能是 ASCII 字符或非法字符，避免死循环
}

Hanz2Piny::Unicode Hanz2Piny::utf8_to_unicode(const std::string& s, const int pos) const
{
    if (pos < 0 || pos >= static_cast<int>(s.size()))
    {
        return 0;    // 无效位置
    }
    unsigned char c = static_cast<unsigned char>(s[pos]);
    if (c < 0x80)
    {
        return c;    // ASCII 字符直接返回
    }
    else if ((c & 0xE0) == 0xC0)
    {
        // 2 字节 UTF-8 字符
        if (pos + 1 >= static_cast<int>(s.size()))
        {
            return 0;    // 不足两个字节
        }
        return ((c & 0x1F) << 6) | (static_cast<unsigned char>(s[pos + 1]) & 0x3F);
    }
    else if ((c & 0xF0) == 0xE0)
    {
        // 3 字节 UTF-8 字符
        if (pos + 2 >= static_cast<int>(s.size()))
        {
            return 0;    // 不足三个字节
        }
        return ((c & 0x0F) << 12) | ((static_cast<unsigned char>(s[pos + 1]) & 0x3F) << 6)
            | (static_cast<unsigned char>(s[pos + 2]) & 0x3F);
    }
    else if ((c & 0xF8) == 0xF0)
    {
        // 4 字节 UTF-8 字符
        if (pos + 3 >= static_cast<int>(s.size()))
        {
            return 0;    // 不足四个字节
        }
        return ((c & 0x07) << 18) | ((static_cast<unsigned char>(s[pos + 1]) & 0x3F) << 12)
            | ((static_cast<unsigned char>(s[pos + 2]) & 0x3F) << 6)
            | (static_cast<unsigned char>(s[pos + 3]) & 0x3F);
    }
    return 0;
}

// 基于 UTF-8 查找对应汉字的拼音。
// s 为 UTF-8 编码的字符序列，可以包含多个汉字。处理完每个汉字后，返回
// pair<bool, vector<string>>，first 表示该汉字是否成功转换拼音，second
// 该汉字具体转换的拼音列表（多音字）。
// 非汉字不作任何修改，原样返回。
vector<pair<bool, vector<string>>>
Hanz2Piny::toPinyinFromUtf8(const std::string& s, const bool with_tone, const bool replace_unknown, const std::string& replace_unknown_with) const
{
    vector<pair<bool, vector<string>>> pinyin_list_list;

    if (!isUtf8(s))
    {
        static const auto null_pair = make_pair(false, vector<string>());
        pinyin_list_list.emplace_back(null_pair);
        return (pinyin_list_list);
    }

    for (auto iter = s.cbegin(); iter != s.cend(); NULL)
    {
        // 将单个字符（可能是汉字，也可能非汉字）的 UTF-8 转换为 unicode
        auto iter_old = iter;
        auto length = guess_utf8_char_length(s, iter - s.cbegin());
        Unicode unicode = utf8_to_unicode(s, iter - s.cbegin());
        iter += length;    // 移动到下一个字符

        // 获取字符对应拼音（如果有的话），存在多音字所以可能返回多个拼音
        vector<string> pinyin_list;
        pinyin_list = toPinyinFromUnicode(unicode, with_tone);

        // 对于无法转换出对应拼音的字符，要么返回指定字符串，要么原样返回
        bool ok = !pinyin_list.empty();
        if (!ok)
        {
            if (replace_unknown)
            {
                pinyin_list.emplace_back(replace_unknown_with);
            }
            else
            {
                pinyin_list.emplace_back(iter_old, iter);
            }
        }

        pinyin_list_list.push_back(make_pair(ok, pinyin_list));
    }

    return (pinyin_list_list);
}

const Hanz2Piny::Unicode Hanz2Piny::begin_hanzi_unicode_ = 0X4E00;
const Hanz2Piny::Unicode Hanz2Piny::end_hanzi_unicode_ = 0X9FA5;

// 0）基于 unicode 顺序的列表；
// 1）即便某个 unicode 无对应汉字拼音，也需要保留其位置；
// 2）多音字的多个拼音用空格分割，不能有多于的其他空格；
// 3）姓氏异读位于第一个；
