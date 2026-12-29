#pragma once

#include "Definition.h"
#include "Encryption/CAPI.h"
#include <array>
#include <memory>
#include <string_view>

// Fusion event arguments use UTF-16 positions even where wchar_t is 32 bits.
// Keep one code unit per element through Boost.Regex, including file inputs.
namespace splitter {
using Text = std::wstring;
using Args = std::array<Text, 5>;

inline bool loadBytes(Split& parser, std::string_view bytes, const Text& password, bool unicode) {
    std::string plain;
    if (!password.empty()) {
        const auto units = to_utf16_bytes(password);
        uint8_t key[ENCRYPTION_AES_KEY_SIZE], iv[ENCRYPTION_AES_IV_SIZE];
        plain.resize(bytes.size());
        size_t written = 0;
        if (Encryption_DeriveKeyAndIv(units.data(), units.size(), key, iv) != ENCRYPTION_OK ||
            Encryption_DecryptBuffer(key, iv, reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(),
                                     reinterpret_cast<uint8_t*>(plain.data()), plain.size(), &written) != ENCRYPTION_OK)
            return false;
        bytes = std::string_view(plain.data(), written);
    }
    Text source;
    if (!Split::LoadData(source, bytes.data(), bytes.size(), unicode)) return false;
    if constexpr (sizeof(wchar_t) > 2) {
        auto units = to_utf16_string(source);
        source.assign(units.begin(), units.end());
    }
    parser.SetUnicode(unicode);
    return parser.LoadData(source);
}

class Events {
    std::shared_ptr<GlobalData> app;
    Split parser;
    bool autoSplit = false, cache = false;
    struct Loop {
        Text name, value;
        int position = 0;
        bool active = false;
        std::optional<Text> replacement;
    };
    std::array<Loop, 6> loops;
    Text result;

    static const wchar_t* safe(const wchar_t* text) { return text ? text : L""; }
    const wchar_t* source(const Text& src) const {
        return src.empty() ? parser.GetSplitData() : src.c_str();
    }
    template<class Emit>
    std::optional<Text> event(int id, const Text& name, const Text& value, int position, Emit& emit) {
        auto& loop = loops[id];
        auto saved = std::move(loop);
        loop = {name, value, position, true, std::nullopt};
        try {
            emit(id);
        } catch (...) {
            loop = std::move(saved);
            throw;
        }
        auto replacement = std::move(loop.replacement);
        if (saved.active) loop = std::move(saved);
        else loop.active = false;
        return replacement;
    }

public:
    explicit Events(std::shared_ptr<GlobalData> data) : app(std::move(data)) {}

    bool condition(int id, const Text& value, const Text& pattern) const {
        if (id == 3 || id == 4)
            return parser.StringMatchRegex(source(value), NewLineEscape(pattern.c_str()).c_str(), id == 4);
        return id >= 0 && id < 6 && loops[id].active && loops[id].name == value;
    }

    // File contents come from Fusion's resource resolver. A failed read never
    // triggers auto-split or replaces the previously loaded script.
    bool file(std::string_view bytes, const Text& password, bool unicode) {
        if (!loadBytes(parser, bytes, password, unicode)) return false;
        if (autoSplit) app->split(parser, cache);
        return true;
    }

    template<class Emit>
    void action(int id, const Args& s, int number, Emit emit) {
        const auto pattern = [&](int i) { return NewLineEscape(s[i].c_str()); };
        switch (id) {
        case 0:
            parser.ResetSplit();
            for (int i : {ONIT_SSV, ONIT_KWPV, ONIT_MSS}) loops[i].value.clear();
            break;
        case 2:
            parser.LoadData(s[0]);
            if (autoSplit) app->split(parser, cache);
            break;
        case 3: parser.ResetRegexFlag(); break;
        case 4: parser.SetRegexFlag(static_cast<RegexFlag>(number)); break;
        case 5: parser.SetCaseInsensitive(number != 0); break;
        case 6:
            parser.InitRegex(pattern(0).c_str(), pattern(1).c_str(), pattern(2).c_str(),
                             pattern(3).c_str(), pattern(4).c_str());
            break;
        case 7: parser.InitSplit(pattern(0).c_str()); break;
        case 8: parser.InitEmptyLine(pattern(0).c_str()); break;
        case 9: parser.InitComment(pattern(0).c_str()); break;
        case 10: parser.InitIndent(pattern(0).c_str()); break;
        case 11: parser.InitKeyWord(pattern(0).c_str()); break;
        case 12: app->split(parser, cache); break;
        case 13: case 16: {
            const int trigger = id == 13 ? ONIT_SSV : ONIT_MSS;
            const auto snapshot = id == 13 ? *parser.GetSplitVec() : *parser.GetSubStringVec();
            for (const auto& item : snapshot) event(trigger, s[0], item, 0, emit);
            break;
        }
        case 14: {
            const auto snapshot = *parser.GetKeyWordVec();
            for (const auto& [pos, name] : snapshot)
                event(ONIT_KWPV, s[0], name, static_cast<int>(pos), emit);
            break;
        }
        case 15: parser.GetAllSubString(source(s[0]), pattern(1).c_str()); break;
        case 17: autoSplit = number != 0; break;
        case 18: case 20:
            result = replaceEach(s[0], pattern(1), parser.GetRegexFlag(), id == 20,
                [&](const Text& token) { return event(ONIT_RPE, s[2], token, 0, emit); });
            break;
        case 19: loops[ONIT_RPE].replacement = s[0]; break;
        case 21: cache = number != 0; break;
        }
    }

    int number(int id, int index, const Text& a, const Text& b) {
        switch (id) {
        case 1: return parser.GetSubStringPos(source(a), NewLineEscape(b.c_str()).c_str(), size_t(index));
        case 4: return static_cast<int>(parser.GetSubStringSize());
        case 7: return static_cast<int>(parser.GetSplitSize());
        case 11: return a.empty() ? parser.GetNextKeyWordPos(index)
                                 : parser.GetNextKeyWordPos(index, NewLineEscape(a.c_str()).c_str());
        case 12: return static_cast<int>(parser.GetKeyWordPairVecSize());
        case 14: return parser.GetKeyWordPos(index);
        case 16: return loops[ONIT_KWPV].position;
        default: return 0;
        }
    }

    // The caller copies this view into a Runtime string before another event.
    std::wstring_view text(int id, int index, const Text& a, const Text& b, const Text& c) {
        switch (id) {
        case 0: {
            const auto pattern = NewLineEscape(b.c_str());
            return a.empty() ? parser.ReplaceStr(pattern.c_str(), c.c_str())
                             : parser.ReplaceStr(a.c_str(), pattern.c_str(), c.c_str());
        }
        case 2: return parser.GetMatchResult();
        case 3: return parser.GetMatchResult(source(a), NewLineEscape(b.c_str()).c_str(), size_t(index));
        case 5: return safe(parser.GetSubString(index));
        case 6: return loops[ONIT_MSS].value;
        case 8: return safe(parser.GetSplit(index));
        case 9: return loops[ONIT_SSV].value;
        case 10: return safe(a.empty() ? parser.GetNextKeyWord(index)
                                      : parser.GetNextKeyWord(index, NewLineEscape(a.c_str()).c_str()));
        case 13: return safe(parser.GetKeyWord(index));
        case 15: return loops[ONIT_KWPV].value;
        case 17: return parser.GetSplitData();
        case 18: return loops[ONIT_RPE].value;
        case 19: return result;
        default: return {};
        }
    }

    const std::vector<Text>& matches() const { return *parser.GetSubStringVec(); }
};
} // namespace splitter
