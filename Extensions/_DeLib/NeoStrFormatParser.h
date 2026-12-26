#pragma once

#include <algorithm>
#include <functional>
#include "NeoStrFormats.h"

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

    enum class Style {
        Unknown, CharOffsetX, CharOffsetY, RemarkOffsetX, RemarkOffsetY, IConOffsetX,
        IConOffsetY, IConScale, IConResample, Align, Shake, Color, Face, Size,
        Bold, NoBold, Italic, NoItalic, Underline, NoUnderline, StrikeOut, NoStrikeOut
    };

    Style GetStyle() const {
        static constexpr std::pair<View, Style> names[] = {
            {L"CharOffsetX", Style::CharOffsetX},
            {L"CharOffsetY", Style::CharOffsetY},
            {L"RemarkOffsetX", Style::RemarkOffsetX},
            {L"RemarkOffsetY", Style::RemarkOffsetY},
            {L"IConOffsetX", Style::IConOffsetX},
            {L"IConOffsetY", Style::IConOffsetY},
            {L"IConScale", Style::IConScale},
            {L"IConResample", Style::IConResample},
            {L"Align", Style::Align},
            {L"Shake", Style::Shake},
            {L"Color", Style::Color}, {L"C", Style::Color},
            {L"Font", Style::Face}, {L"F", Style::Face},
            {L"Size", Style::Size}, {L"S", Style::Size},
            {L"Bold", Style::Bold}, {L"B", Style::Bold},
            {L"!Bold", Style::NoBold}, {L"!B", Style::NoBold},
            {L"Italic", Style::Italic}, {L"I", Style::Italic},
            {L"!Italic", Style::NoItalic}, {L"!I", Style::NoItalic},
            {L"Underline", Style::Underline}, {L"U", Style::Underline},
            {L"!Underline", Style::NoUnderline}, {L"!U", Style::NoUnderline},
            {L"StrikeOut", Style::StrikeOut},
            {L"!StrikeOut", Style::NoStrikeOut}, {L"!S", Style::NoStrikeOut},
        };
        for (const auto& [key, style] : names) if (Is(key)) return style;
        return Style::Unknown;
    }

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
        else if (stack.size() > 1) stack.pop_back();
        Record(at);
    }
    void Reset(NeoStrFormats::FormatBasic at) {
        stack.resize(1);
        Record(at);
    }
};

class NeoStrFormatParser {
    using F = NeoStrFormats;
    using View = std::wstring_view;
    using Command = NeoStrCommand;
    using IconLookup = std::function<DWORD(F::ControlParams&)>;
    using FontHeight = std::function<int(int)>;

    F& out;
    NeoStrFormatStack<F::CharOffsetDisplay, F::FormatCharOffsetDisplay> offset;
    NeoStrFormatStack<F::RemarkDisplay, F::FormatRemarkDisplay> remark;
    NeoStrFormatStack<F::IConDisplay, F::FormatIConDisplay> icon;
    NeoStrFormatStack<DWORD, F::FormatAlign> align;
    NeoStrFormatStack<F::ShakeControl, F::FormatShake> shake;
    NeoStrFormatStack<DWORD, F::FormatColor> color;
    NeoStrFormatStack<LOGFONT, F::FormatFont> font;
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

    template<class T, class Run>
    void Offset(const Command& cmd, NeoStrFormatStack<T, Run>& stack, float T::* field) {
        auto value = stack.Current();
        if (!cmd.closing) {
            const Number n(cmd.param);
            value.*field = cmd.param == L"!" ? stack.Default().*field
                : n.Resolve(value.*field, _stof(n.digits));
        }
        stack.Apply(at, cmd.closing, value);
    }

    using Style = Command::Style;

    bool FontCommand(Style style, const Command& cmd) {
        auto value = font.Current();
        const auto& initial = font.Default();
        const bool reset = cmd.param == L"!";
        if (style == Style::Face) {
            if (reset) {
                std::copy_n(initial.lfFaceName, LF_FACESIZE, value.lfFaceName);
            } else {
                std::fill_n(value.lfFaceName, LF_FACESIZE, L'\0');
                cmd.param.copy(value.lfFaceName, LF_FACESIZE - 1);
            }
        } else if (style == Style::Size) {
            // S historically selects size. Use StrikeOut for the positive style.
            const Number n(cmd.param);
            if (!cmd.closing) value.lfHeight = reset ? initial.lfHeight
                : n.Resolve<long>(value.lfHeight, fontHeight(_stoi(n.digits)));
        } else if (style == Style::Bold) value.lfWeight = FW_BOLD;
        else if (style == Style::NoBold) value.lfWeight = FW_NORMAL;
        else if (style == Style::Italic) value.lfItalic = true;
        else if (style == Style::NoItalic) value.lfItalic = false;
        else if (style == Style::Underline) value.lfUnderline = true;
        else if (style == Style::NoUnderline) value.lfUnderline = false;
        else if (style == Style::StrikeOut) value.lfStrikeOut = true;
        else if (style == Style::NoStrikeOut) value.lfStrikeOut = false;
        else return false;
        font.Apply(at, cmd.closing, value);
        return true;
    }

    DWORD ParseColor(View value) {
        if (value.starts_with(L'#') || value.starts_with(L"0x") || value.starts_with(L"0X"))
            return _h2d(value.data(), value.size());

        Command::Split(value, params);
        const size_t first = params.size() == 4 ? 1 : 0;
        const DWORD alpha = first ? _stoi(params.front()) : 255;
        DWORD rgb = 0;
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

    bool ApplyStyle(const Command& cmd) {
        const auto style = cmd.GetStyle();
        if (style == Style::Unknown) return false;
        if (Ignored(cmd)) return true;
        if (style == Style::CharOffsetX) Offset(cmd, offset, &F::CharOffsetDisplay::charOffsetX);
        else if (style == Style::CharOffsetY) Offset(cmd, offset, &F::CharOffsetDisplay::charOffsetY);
        else if (style == Style::RemarkOffsetX) Offset(cmd, remark, &F::RemarkDisplay::remarkOffsetX);
        else if (style == Style::RemarkOffsetY) Offset(cmd, remark, &F::RemarkDisplay::remarkOffsetY);
        else if (style == Style::IConOffsetX) Offset(cmd, icon, &F::IConDisplay::iConOffsetX);
        else if (style == Style::IConOffsetY) Offset(cmd, icon, &F::IConDisplay::iConOffsetY);
        else if (style == Style::IConScale) Offset(cmd, icon, &F::IConDisplay::iConScale);
        else if (style == Style::IConResample) {
            auto value = icon.Current();
            value.iConResample = cmd.param == L"!" ? icon.Default().iConResample : _stoi(cmd.param) != 0;
            icon.Apply(at, cmd.closing, value);
        } else if (style == Style::Align) {
            const auto value = cmd.param == L"!" ? align.Default()
                : (align.Current() & ~(DT_LEFT | DT_CENTER | DT_RIGHT)) | _stoi(cmd.param);
            align.Apply(at, cmd.closing, value);
        } else if (style == Style::Shake) Shake(cmd);
        else if (style == Style::Color) {
            const Number n(cmd.param);
            const auto value = cmd.closing || cmd.param == L"!" ? color.Default()
                : n.Resolve(color.Current(), ParseColor(n.digits));
            color.Apply(at, cmd.closing, value);
        } else return FontCommand(style, cmd);
        return true;
    }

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
    NeoStrFormatParser(F& out, const LOGFONT& initial, DWORD argb, DWORD flags,
        FontHeight fontHeight, IconLookup lookup)
        : out(out), offset(out.charOffsetFormat, out.charOffsetDisplay),
          remark(out.remarkDisplayFormat, out.remarkDisplay),
          icon(out.iConDisplayFormat, out.iConDisplay), align(out.alignFormat, flags),
          shake(out.shakeFormat, {}), color(out.colorFormat, argb), font(out.fontFormat, initial),
          fontHeight(std::move(fontHeight)), lookup(std::move(lookup)) {
        out.triggerFormat.clear();
        out.tagFormat.clear();
        out.remarkFormat.clear();
        out.iConFormat.clear();
        out.bShake = false;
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
