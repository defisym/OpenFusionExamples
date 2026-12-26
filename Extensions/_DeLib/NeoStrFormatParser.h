#pragma once

#include <algorithm>
#include <functional>
#include <utility>
#include "NeoStrFormats.h"
#include "StrNum.h"

// A command owns no text. Views are valid only during this parse.
struct NeoStrCommand {
    using View = std::wstring_view;
    View name;
    View param;
    bool closing = false;

    static View Trim(View value) { return GetTrimmedStr(value); }

    // Brackets inside a remark belong to its payload. An escaped '['
    // does not open a nested command.
    static size_t FindEnd(View text) {
        size_t depth = 0;
        for (size_t i = 1; i < text.size(); ++i) {
            if (text[i] == L'\\' && i + 1 < text.size() && text[i + 1] == L'[') {
                ++i;
            } else if (text[i] == L'[') {
                ++depth;
            } else if (text[i] == L']') {
                if (!depth) return i;
                --depth;
            }
        }
        return View::npos;
    }

    NeoStrCommand(View name, View param) : name(name), param(param) {}

    explicit NeoStrCommand(View body) {
        closing = body.starts_with(L'/');
        if (closing) body.remove_prefix(1);
        const auto equal = body.find(L'=');
        name = Trim(body.substr(0, equal));
        if (closing) param = name;
        else if (equal != View::npos) param = Trim(body.substr(equal + 1));
        if (param.empty()) param = DEFAULT_PARAM;
    }

    bool Is(View key) const { return StringViewIEqu(name, key); }

    static void Split(View text, NeoStrFormats::ControlParams& result) {
        result.clear();
        for (;;) {
            const auto comma = text.find(L',');
            result.push_back(Trim(text.substr(0, comma)));
            if (comma == View::npos) return;
            text.remove_prefix(comma + 1);
        }
    }
};

// A stack is local to one parse. Layout only retains the resulting runs.
template<class T, class Run>
class NeoStrFormatStack {
    std::vector<T> stack;
    size_t floor = 1;
    std::vector<Run>& runs;

    void Record(NeoStrFormats::FormatBasic at) {
        if (!runs.empty() && runs.back().start == at.start) {
            // Preserve the original newline-inclusive offset of a coalesced run.
            runs.back() = Run{static_cast<NeoStrFormats::FormatBasic>(runs.back()), stack.back()};
        } else {
            runs.push_back(Run{at, stack.back()});
        }
    }

public:
    NeoStrFormatStack(std::vector<Run>& runs, T initial) : stack{initial}, runs(runs) {
        runs.clear();
        Record({});
    }
    const T& Current() const { return stack.back(); }
    const T& Default() const { return stack.front(); }
    void Apply(NeoStrFormats::FormatBasic at, bool closing, const T& value) {
        if (!closing) stack.push_back(value);
        else if (stack.size() > floor) stack.pop_back();
        Record(at);
    }
    // A closing tag inside a named format cannot pop the outer style.
    size_t EnterScope() { return std::exchange(floor, stack.size()); }
    void LeaveScope(NeoStrFormats::FormatBasic at, size_t parent) {
        if (stack.size() > floor) {
            stack.resize(floor);
            Record(at);
        }
        floor = parent;
    }
    void Reset(NeoStrFormats::FormatBasic at) {
        stack.resize(1);
        Record(at);
    }
};

class NeoStrFormatDefinitions;

class NeoStrFormatParser {
    friend class NeoStrFormatDefinitions;
    using F = NeoStrFormats;
    using View = std::wstring_view;
    using Command = NeoStrCommand;
    using IconLookup = std::function<std::uint32_t(F::ControlParams&)>;
    using FontHeight = std::function<int(int)>;

    F& out;
    const NeoStrFormatDefinitions& definitions;
    NeoStrFormatStack<F::CharOffsetDisplay, F::FormatCharOffsetDisplay> offset;
    NeoStrFormatStack<F::RemarkDisplay, F::FormatRemarkDisplay> remark;
    NeoStrFormatStack<F::IConDisplay, F::FormatIConDisplay> icon;
    NeoStrFormatStack<std::uint32_t, F::FormatAlign> align;
    NeoStrFormatStack<F::ShakeControl, F::FormatShake> shake;
    NeoStrFormatStack<std::uint32_t, F::FormatColor> color;
    NeoStrFormatStack<NeoStrFontStyle, F::FormatFont> font;
    FontHeight fontHeight;
    IconLookup lookup;
    F::ControlParams params, exceptions;
    bool ignoring = false;
    F::FormatBasic at{};

    struct Number {
        View digits;
        int sign = 0;
        explicit Number(View value) : digits(value) {
            if (value.starts_with(L'+')) sign = 1;
            if (value.starts_with(L'-')) sign = -1;
            if (sign || value.starts_with(L'\\')) digits.remove_prefix(1);
        }
        template<class T>
        T Resolve(T current, T value) const {
            if (!sign) return value;
            return sign > 0 ? current + value : current - value;
        }
    };

    template<auto Stack, auto Field>
    void Offset(const Command& cmd) {
        auto& stack = this->*Stack;
        auto value = stack.Current();
        if (!cmd.closing) {
            const Number n(cmd.param);
            value.*Field = cmd.param == L"!" ? stack.Default().*Field
                : n.Resolve(value.*Field, _stof(n.digits));
        }
        stack.Apply(at, cmd.closing, value);
    }

    template<auto Field, auto Value>
    void SetFont(const Command& cmd) {
        auto value = font.Current();
        value.*Field = Value;
        font.Apply(at, cmd.closing, value);
    }

    template<int NeoStrFontStyle::*Field, bool points = false>
    void FontNumber(const Command& cmd) {
        auto value = font.Current();
        if (cmd.param == L"!") value.*Field = font.Default().*Field;
        else if (!cmd.closing) {
            const Number n(cmd.param);
            const int amount = _stoi(n.digits);
            value.*Field = n.Resolve(value.*Field, points ? fontHeight(amount) : amount);
        }
        font.Apply(at, cmd.closing, value);
    }

    void Face(const Command& cmd) {
        auto value = font.Current();
        if (!cmd.closing) value.face = cmd.param == L"!" ? View(font.Default().face) : cmd.param;
        font.Apply(at, cmd.closing, value);
    }

    void Resample(const Command& cmd) {
        auto value = icon.Current();
        value.iConResample = cmd.param == L"!" ? icon.Default().iConResample : _stoi(cmd.param) != 0;
        icon.Apply(at, cmd.closing, value);
    }

    void Align(const Command& cmd) {
        const auto value = cmd.param == L"!" ? align.Default()
            : (align.Current() & ~(NeoStrAlign::Center | NeoStrAlign::Right)) | _stoi(cmd.param);
        align.Apply(at, cmd.closing, value);
    }

    void Color(const Command& cmd) {
        out.hasColorCommands = true;
        const Number n(cmd.param);
        const auto value = cmd.closing || cmd.param == L"!" ? color.Default()
            : n.Resolve(color.Current(), ParseColor(n.digits));
        color.Apply(at, cmd.closing, value);
    }

    std::uint32_t ParseColor(View value) {
        if (value.starts_with(L'#') || value.starts_with(L"0x") || value.starts_with(L"0X"))
            return _h2d(value.data(), value.size());

        Command::Split(value, params);
        const size_t first = params.size() == 4 ? 1 : 0;
        const std::uint32_t alpha = first ? _stoi(params.front()) : 255;
        std::uint32_t rgb = 0;
        for (size_t i = first; i < first + 3; ++i) {
            rgb <<= 8;
            if (i < params.size()) rgb |= _stoi(params[i]);
        }
        return (alpha << 24) | rgb;
    }

    void Shake(const Command& cmd) {
        auto value = shake.Current();
        if (!cmd.closing) {
            Command::Split(cmd.param, params);
            value.shakeType = F::GetShakeTypeByName(params[0]);
            if (params.size() > 1) value.amplitude = _stod(params[1]);
            if (params.size() > 2) value.timerCoef = _stod(params[2]);
            if (params.size() > 3) value.charOffset = _stod(params[3]);
            value.charOffset *= 360;
            out.bShake |= value.shakeType != F::ShakeType::ShakeType_None;
        }
        shake.Apply(at, cmd.closing, value);
    }

    using Handler = void (NeoStrFormatParser::*)(const Command&);
    struct Rule {
        View name, alias;
        Handler apply;
    };

    // Each reversible style is declared once. S selects size, while !S
    // historically disables strikeout.
    static const Rule* FindStyle(View name) {
        using P = NeoStrFormatParser;
        using FontStyle = NeoStrFontStyle;
        static constexpr Rule rules[] = {
            {L"Font", L"F", &P::Face},
            {L"Size", L"S", &P::FontNumber<&FontStyle::height, true>},
            {L"Weight", L"W", &P::FontNumber<&FontStyle::weight>},
            {L"Bold", L"B", &P::SetFont<&FontStyle::weight, 700>},
            {L"!Bold", L"!B", &P::SetFont<&FontStyle::weight, 400>},
            {L"Italic", L"I", &P::SetFont<&FontStyle::italic, true>},
            {L"!Italic", L"!I", &P::SetFont<&FontStyle::italic, false>},
            {L"Underline", L"U", &P::SetFont<&FontStyle::underline, true>},
            {L"!Underline", L"!U", &P::SetFont<&FontStyle::underline, false>},
            {L"StrikeOut", {}, &P::SetFont<&FontStyle::strikeOut, true>},
            {L"!StrikeOut", L"!S", &P::SetFont<&FontStyle::strikeOut, false>},
            {L"Color", L"C", &P::Color},
            {L"Shake", {}, &P::Shake},
            {L"Align", {}, &P::Align},
            {L"CharOffsetX", {}, &P::Offset<&P::offset, &F::CharOffsetDisplay::charOffsetX>},
            {L"CharOffsetY", {}, &P::Offset<&P::offset, &F::CharOffsetDisplay::charOffsetY>},
            {L"RemarkOffsetX", {}, &P::Offset<&P::remark, &F::RemarkDisplay::remarkOffsetX>},
            {L"RemarkOffsetY", {}, &P::Offset<&P::remark, &F::RemarkDisplay::remarkOffsetY>},
            {L"IConOffsetX", {}, &P::Offset<&P::icon, &F::IConDisplay::iConOffsetX>},
            {L"IConOffsetY", {}, &P::Offset<&P::icon, &F::IConDisplay::iConOffsetY>},
            {L"IConScale", {}, &P::Offset<&P::icon, &F::IConDisplay::iConScale>},
            {L"IConResample", {}, &P::Resample},
        };
        if (name.empty()) return nullptr;
        for (const auto& rule : rules) {
            if (StringViewIEqu(name, rule.name) || StringViewIEqu(name, rule.alias)) return &rule;
        }
        return nullptr;
    }

    struct Scope {
        View name;
        size_t offset, remark, icon, align, shake, color, font;
    };
    std::vector<Scope> scopes;

    void EnterScope(View name) {
        scopes.push_back({name, offset.EnterScope(), remark.EnterScope(), icon.EnterScope(),
            align.EnterScope(), shake.EnterScope(), color.EnterScope(), font.EnterScope()});
    }

    void LeaveScope() {
        const auto& parent = scopes.back();
        offset.LeaveScope(at, parent.offset);
        remark.LeaveScope(at, parent.remark);
        icon.LeaveScope(at, parent.icon);
        align.LeaveScope(at, parent.align);
        shake.LeaveScope(at, parent.shake);
        color.LeaveScope(at, parent.color);
        font.LeaveScope(at, parent.font);
        scopes.pop_back();
    }

    bool ApplyStyle(const Command& cmd);

    bool Ignored(const Command& cmd) const {
        if (!ignoring) return false;
        for (auto name : exceptions) if (cmd.Is(name)) return false;
        return true;
    }

    void Trigger(const Command& cmd) {
        if (cmd.closing) {
            if (!out.triggerFormat.empty()) {
                auto& last = out.triggerFormat.back();
                last.triggerLength = at.startWithNewLine - last.startWithNewLine;
            }
            return;
        }
        const auto comma = cmd.param.find(L',');
        auto& item = out.triggerFormat.emplace_back(at.start, at.startWithNewLine,
            std::wstring(Command::Trim(cmd.param.substr(0, comma))));
        if (comma != View::npos) item.content = Command::Trim(cmd.param.substr(comma + 1));
    }

    void Remark(View param) {
        const auto comma = param.find(L',');
        if (comma == View::npos) return;
        const int length = _stoi(param.substr(0, comma));
        if (length) out.remarkFormat.emplace_back(at.start, at.startWithNewLine,
            static_cast<size_t>(length), std::wstring(Command::Trim(param.substr(comma + 1))));
    }

    bool Handle(const Command& cmd, size_t rawStart, wchar_t*& dest) {
        if (cmd.Is(L"^")) {
            ignoring = true;
            Command::Split(cmd.param, exceptions);
        } else if (cmd.Is(L"!^")) {
            ignoring = false;
        } else if (cmd.Is(L"Trigger")) {
            Trigger(cmd);
            // Legacy literal mode also copies a matched closing trigger.
            return !cmd.closing || out.triggerFormat.empty();
        } else if (cmd.Is(L"Tag")) {
            Command::Split(cmd.param, params);
            out.tagFormat.emplace_back(at.start, at.startWithNewLine, rawStart, params);
        } else if (cmd.Is(L"!")) {
            while (!scopes.empty()) LeaveScope();
            // Icon and remark display settings have independent scopes.
            offset.Reset(at);
            align.Reset(at);
            shake.Reset(at);
            color.Reset(at);
            font.Reset(at);
        } else if (cmd.Is(L"Remark")) {
            if (!Ignored(cmd)) Remark(cmd.param);
        } else if (cmd.Is(L"ICon")) {
            if (!Ignored(cmd)) {
                Command::Split(cmd.param, params);
                std::ranges::reverse(params);
                out.iConFormat.push_back({at, lookup(params)});
                *dest++ = DEFAULT_CHARACTER;
            }
        } else return ApplyStyle(cmd);
        return true;
    }

public:
    NeoStrFormatParser(F& out, const NeoStrFontStyle& initial, std::uint32_t argb, std::uint32_t flags,
        FontHeight fontHeight, IconLookup lookup, const NeoStrFormatDefinitions& definitions)
        : out(out), definitions(definitions),
          offset(out.charOffsetFormat, out.charOffsetDisplay),
          remark(out.remarkDisplayFormat, out.remarkDisplay),
          icon(out.iConDisplayFormat, out.iConDisplay), align(out.alignFormat, flags),
          shake(out.shakeFormat, {}), color(out.colorFormat, argb), font(out.fontFormat, initial),
          fontHeight(std::move(fontHeight)), lookup(std::move(lookup)) {
        out.triggerFormat.clear();
        out.tagFormat.clear();
        out.remarkFormat.clear();
        out.iConFormat.clear();
        out.bShake = false;
        out.hasColorCommands = false;
    }

    // Raw and filtered text use separate buffers of at least length + 1.
    // The raw-prefix operation terminates the raw buffer at the matching boundary.
    void Parse(wchar_t* raw, size_t length, wchar_t* filtered, size_t flags,
        size_t operation, size_t limit) {
        auto* src = raw;
        auto* dest = filtered;
        size_t newlines = 0;
        while (src != raw + length) {
            if (*src == L'\\' && src[1] == L'[') {
                *dest++ = L'[';
                src += 2;
                continue;
            }
            const View remaining(src, raw + length - src);
            const auto end = *src == L'[' ? Command::FindEnd(remaining) : View::npos;
            if (end != View::npos) {
                const auto saved = static_cast<size_t>(dest - filtered);
                at = {saved - newlines, saved};
                if (!Handle(Command(remaining.substr(1, end - 1)), src - raw, dest)
                    && !(flags & FORMAT_IGNORE_UNKNOWN)) {
                    dest = std::copy_n(src, end + 1, dest);
                }
                src += end + 1;
            } else {
                if (*src == L'[' && (flags & FORMAT_IGNORE_INCOMPLETE)) break;
                if (*src == L'\n' || (*src == L'\r' && src[1] == L'\n')) ++newlines;
                *dest++ = *src++;
            }
            if ((operation & FORMAT_OPERATION_GetRawStringByFilteredStringLength)
                && static_cast<size_t>(dest - filtered) >= limit) {
                *src = L'\0';
                throw NeoStrFormatException("Get Raw String By Filtered String Length",
                    FORMAT_OPERATION_GetRawStringByFilteredStringLength);
            }
        }
        *dest = L'\0';
        if (!out.triggerFormat.empty() && !out.triggerFormat.back().triggerLength) {
            auto& last = out.triggerFormat.back();
            last.triggerLength = dest - filtered - last.startWithNewLine;
        }
    }
};

// A definition owns its arguments. Resolve handlers once, but evaluate relative
// values against the active font, color and offsets each time the tag opens.
class NeoStrFormatDefinitions {
    using View = std::wstring_view;
    using Command = NeoStrCommand;
    using Parser = NeoStrFormatParser;

    struct Step {
        const Parser::Rule* rule;
        std::wstring param;
    };
    struct Definition {
        std::wstring name;
        std::vector<Step> steps;
    };
    std::vector<Definition> entries;
    size_t revision = 0;

    static auto Find(auto& items, View name) {
        return std::ranges::find_if(items, [name](const Definition& entry) {
            return StringViewIEqu(name, entry.name);
        });
    }

public:
    size_t Revision() const { return revision; }

    const std::vector<Step>* Lookup(View name) const {
        const auto it = Find(entries, name);
        return it == entries.end() ? nullptr : &it->steps;
    }

    bool DefineFormat(View expression) {
        const auto equal = expression.find(L'=');
        if (equal == View::npos) return false;
        const auto name = Command::Trim(expression.substr(0, equal));
        auto text = Command::Trim(expression.substr(equal + 1));
        if (name.empty() || name.find_first_of(L"[]/,\r\n") != View::npos
            || Parser::FindStyle(name)) return false;
        for (auto reserved : {L"^", L"!^", L"!", L"Trigger", L"Tag", L"Remark", L"ICon"}) {
            if (StringViewIEqu(name, reserved)) return false;
        }

        const auto it = Find(entries, name);
        if (text.empty()) {
            if (it == entries.end()) return false;
            entries.erase(it);
            ++revision;
            return true;
        }

        // Compile into a temporary so a bad replacement keeps the old definition.
        // Only opening built-in styles are reversible. No callbacks or recursion.
        Definition next{std::wstring(name), {}};
        while (!text.empty()) {
            if (!text.starts_with(L'[')) return false;
            const auto end = Command::FindEnd(text);
            if (end == View::npos) return false;
            const auto body = text.substr(1, end - 1);
            if (body.find(L'[') != View::npos) return false;
            const Command cmd(body);
            const auto* rule = Parser::FindStyle(cmd.name);
            if (cmd.closing || !rule) return false;
            next.steps.push_back({rule, std::wstring(cmd.param)});
            text = Command::Trim(text.substr(end + 1));
        }
        if (it == entries.end()) entries.push_back(std::move(next));
        else *it = std::move(next);
        ++revision;
        return true;
    }
};

inline bool NeoStrFormatParser::ApplyStyle(const Command& cmd) {
    if (const auto* rule = FindStyle(cmd.name)) {
        if (!Ignored(cmd)) (this->*rule->apply)(cmd);
        return true;
    }
    const auto* steps = definitions.Lookup(cmd.name);
    if (!steps) return false;
    if (Ignored(cmd)) return true;
    if (cmd.closing) {
        if (!scopes.empty() && cmd.Is(scopes.back().name)) LeaveScope();
    } else {
        EnterScope(cmd.name);
        for (const auto& step : *steps) {
            (this->*step.rule->apply)(Command(step.rule->name, step.param));
        }
    }
    return true;
}
