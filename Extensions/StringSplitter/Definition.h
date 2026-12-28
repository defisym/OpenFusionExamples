#pragma once

#include "Split.h"
#include <map>
#include <optional>

#define ONIT_SSV	0
#define ONIT_KWPV	1
#define ONIT_MSS	2
#define ONIT_RPE    5

struct GlobalData {
	std::map<size_t, SplitResult> data;

    void split(Split& parser, bool cache) {
        if (!cache) return parser.SplitData();
        const auto hash = parser.GetHash();
        const auto it = data.find(hash);
        if (it != data.end()) {
            parser.SetResult(&it->second);
        } else {
            parser.SplitData();
            parser.GetResult(&data[hash]);
        }
    }
};

namespace splitter {

// Both Fusion actions visit matches in the original pass, then apply the
// returned replacement to *all* occurrences of that matched pattern.
template<class Callback>
std::wstring replaceEach(std::wstring src, const std::wstring& pattern, RegexFlag flags,
                         bool repeat, Callback callback) {
    const wregex search(pattern, flags);
    wsmatch match;
    do {
        auto result = src;
        auto first = src.cbegin();
        while (regex_search(first, src.cend(), match, search)) {
            first = match[0].second;
            if (match[0].first == first) {
                // There is no token to replace. Never expand an empty pattern.
                if (first == src.cend()) break;
                ++first;
                continue;
            }
            const auto token = match[0].str();
            if (const auto replacement = callback(token)) {
                result = regex_replace(result, wregex(token), replacement->c_str());
            }
        }
        if (!repeat || result == src) return result;
        src = std::move(result);
    } while (regex_search(src, search));
    return src;
}

} // namespace splitter
