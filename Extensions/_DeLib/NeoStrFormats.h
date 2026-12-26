#pragma once

#include "NeoStrDefinitions.h"
#include "NeoStrLayout.h"
#include <string>
#include <string_view>
#include <vector>

// Only parsed runs and display defaults survive a parse.
struct NeoStrFormats {
    using ControlParams = std::vector<std::u32string_view>;
    // Escapes and inline icons can occupy several raw code points.
    struct SourceSpan { size_t begin, end; };
    std::vector<SourceSpan> source;

    static constexpr bool NameEquals(std::u32string_view a, std::u32string_view b) {
        if (a.size() != b.size()) return false;
        const auto fold = [](char32_t ch) { return ch >= U'A' && ch <= U'Z' ? ch + 32 : ch; };
        for (size_t i = 0; i < a.size(); ++i) if (fold(a[i]) != fold(b[i])) return false;
        return true;
    }

    bool bShake = false;

    enum class ShakeType {
        ShakeType_None = 0,
        ShakeType_X,
        ShakeType_Y,
        ShakeType_Random,
    };

    struct ShakeControl {
        ShakeType shakeType = ShakeType::ShakeType_None;

        double amplitude = 1.0;
        // higher, faster
        double timerCoef = 1.0;
        // offset between characters
        // mul 360 = actual offset
        double charOffset = 1.0 / 6.0;
    };

    static ShakeType GetShakeTypeByName(std::u32string_view name) {
        if (NameEquals(name, U"X")) return ShakeType::ShakeType_X;
        if (NameEquals(name, U"Y")) return ShakeType::ShakeType_Y;
        if (NameEquals(name, U"Random") || NameEquals(name, U"R"))
            return ShakeType::ShakeType_Random;
        return ShakeType::ShakeType_None;
    }

    struct FormatBasic {
        size_t start;
        size_t startWithNewLine;
    };

    // for trigger
    struct FormatTrigger :FormatBasic {
        // ------
        // updated during parsing
        // ------
        size_t triggerLength = 0;
        std::u32string triggerName;
        std::u32string content;

        // ------
        // updated during rendering
        // ------
        CharSize* pCharSizeArr = nullptr;
        CharPos* pCharPosArr = nullptr;

        FormatTrigger(size_t start, size_t startWithNewLine,
            const std::u32string& trigger) :FormatBasic{ start, startWithNewLine } {
            this->triggerName = trigger;
        }
        FormatTrigger(size_t start, size_t startWithNewLine,
            const std::u32string& trigger, const std::u32string& content)
        :FormatTrigger{ start, startWithNewLine,trigger } {
            this->content = content;
        }
    };

    std::vector<FormatTrigger> triggerFormat;

    // for tag
    struct FormatTag :FormatBasic {
        // ------
        // updated during parsing
        // ------
        size_t rawStart;
        std::u32string callbackName;
        std::vector<std::u32string> callbackParams;

        FormatTag(size_t start, size_t startWithNewLine,
            size_t rawStart, const ControlParams& controlParams) :FormatBasic{ start, startWithNewLine } {
            this->rawStart = rawStart;

            auto it = controlParams.begin();
            this->callbackName = { it->data(),it->size() };
            ++it;

            for (; it != controlParams.end(); ++it) {
                this->callbackParams.emplace_back(it->data(), it->size());
            }
        }
    };

    std::vector<FormatTag> tagFormat;

    // for remark
    struct FormatRemark :FormatBasic {
        // ------
        // updated during parsing
        // ------

        // remark length
        size_t baseLength = 0;
        std::u32string remark;

        // ------
        // updated during rendering
        // ------
        CharSize* pCharSizeArr = nullptr;
        CharPos* pCharPosArr = nullptr;
        // Zero until the current frame reaches this annotation.
        size_t validLength = 0;

        FormatRemark(size_t start, size_t startWithNewLine,
            size_t baseLength, const std::u32string& remark) :FormatBasic{ start, startWithNewLine } {
            this->baseLength = baseLength;
            this->remark = remark;
        }
    };

    std::vector<FormatRemark> remarkFormat;

    // for icon
    struct FormatICon :FormatBasic {
        // ------
        // updated during parsing
        // ------
        std::uint32_t hImage;

        // ------
        // updated during rendering
        // ------
        int x = 0;
        int y = 0;
        bool visible = false;
    };

    std::vector<FormatICon> iConFormat;

    //---------
    // stack based
    //      syntax:
    //          format records where the format starts, for rendering
    //          stack records the format change during parsing
    //---------

    // for remark control
    struct RemarkDisplay {
        float remarkOffsetX = 0;
        float remarkOffsetY = 0;
    };

    RemarkDisplay remarkDisplay = { 0,0 };

    struct FormatRemarkDisplay :FormatBasic {
        RemarkDisplay remarkDisplay;
    };

    std::vector<FormatRemarkDisplay> remarkDisplayFormat;

    // for icon control
    struct IConDisplay {
        float iConOffsetX = 0;
        float iConOffsetY = 0;

        float iConScale = 1.0;

        bool iConResample = false;
    };

    IConDisplay iConDisplay = { 0,0,1.0,false };

    struct FormatIConDisplay :FormatBasic {
        IConDisplay iConDisplay;
    };

    std::vector<FormatIConDisplay> iConDisplayFormat;

    // for align control
    struct FormatAlign :FormatBasic {
        std::uint32_t dwDTFlags;
    };

    std::vector<FormatAlign> alignFormat;

    struct CharOffsetDisplay {
        float charOffsetX = 0.0f;
        float charOffsetY = 0.0f;
    };

    CharOffsetDisplay charOffsetDisplay = { 0.0f,0.0f };

    struct FormatCharOffsetDisplay :FormatBasic {
        CharOffsetDisplay charOffsetDisplay;
    };

    std::vector<FormatCharOffsetDisplay> charOffsetFormat;

    // for shake control
    struct FormatShake :FormatBasic {
        ShakeControl shakeControl;
    };

    std::vector<FormatShake> shakeFormat;

    // for color control
    struct FormatColor :FormatBasic {
        std::uint32_t color;
    };

    bool hasColorCommands = false;
    std::vector<FormatColor> colorFormat;

    // for font control
    struct FormatFont :FormatBasic {
        NeoStrFontStyle style;
    };

    std::vector<FormatFont> fontFormat;

};
