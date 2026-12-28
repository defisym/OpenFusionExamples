#pragma once
#include <string>
#include <string_view>

// These two edit operations count Fusion string units, including the units
// inside commands. They must not split or renumber the layout's code points.
namespace NeoStrString {
    template<class Unit>
    std::basic_string<Unit> Padding(std::basic_string_view<Unit> text) {
        std::basic_string<Unit> out(text);
        size_t depth = 0;
        for (size_t i = 0; i < text.size(); ++i) {
            if (text[i] == '\\' && i + 1 < text.size() && text[i + 1] == '[') {
                ++i;
                continue;
            }
            if (text[i] == '[') ++depth;
            if (depth) {
                out[i] = Unit(0x25a1);
                if (text[i] == ']') --depth;
            }
        }
        return out;
    }

    template<class Unit>
    size_t NonCommandOffset(std::basic_string_view<Unit> text, size_t start) {
        size_t i = start;
        while (i < text.size()) {
            if (text[i] == '\\' && i + 1 < text.size() && text[i + 1] == '[') ++i;
            if (text[i] != '[') break;
            size_t depth = 1;
            while (++i < text.size()) {
                if (text[i] == '\\' && i + 1 < text.size() && text[i + 1] == '[') ++i;
                else if (text[i] == '[') ++depth;
                else if (text[i] == ']' && --depth == 0) { ++i; break; }
            }
        }
        return i - start;
    }
}
