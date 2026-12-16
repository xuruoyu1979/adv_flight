#pragma once
#ifdef __cplusplus
// Force-included prelude for adv_kys: provides std::formatter for
// std::vector<int> (used by debug LOG calls; GCC 14 lacks range formatting).
#include <format>
#include <string>
#include <vector>

template <>
struct std::formatter<std::vector<int>, char> : std::formatter<std::string, char>
{
    template <class FmtCtx>
    FmtCtx::iterator format(const std::vector<int>& v, FmtCtx& ctx) const
    {
        std::string s = "[";
        for (size_t i = 0; i < v.size(); i++) { s += std::to_string(v[i]); s += (i + 1 < v.size()) ? "," : ""; }
        s += "]";
        return std::formatter<std::string, char>::format(s, ctx);
    }
};
#endif
