// ReSharper disable CppClangTidyClangDiagnosticShadow
// ReSharper disable CppTooWideScopeInitStatement

#pragma once

#include <climits>
#include <memory>
#include <numbers>
#include <vector>
#include <functional>
#include <string_view>
#include <ranges>

#include "NeoStrDefinitions.h"
#include "NeoStrLayout.h"
#include "NeoStrWordBreakHandler.h"

#include "RandGenerator.h"

#include "NeoStrRenderer.h"
#include "NeoStrFormatParser.h"

class NeoStrCore : private NeoStrFormats {
    NeoStrRenderer& renderer;
    NeoStrAdapter& adapter;
    WordBreakHandler& words;
    NeoStrFontStyle initialFont;
    // A host can keep its definitions across renderer recreation. Remarks borrow the same set.
    NeoStrFormatDefinitions localFormats;
    NeoStrFormatDefinitions& formats;
    size_t previousFormatRevision = 0;
    std::uint32_t dwTextColor = 0;
    NeoStrFontMetrics metrics;
    std::vector<std::unique_ptr<NeoStrCore>> remarks;
    int nRowSpace = 0;
    int nColSpace = 0;

    std::uint32_t dwDTFlags;

    // add rectangle on each char, for debug
    bool bDrawRectangle = false;

    unsigned short borderOffsetX = 0;
    unsigned short borderOffsetY = 0;

    bool bVerticalAlignOffset = false;

    bool bTextValid = false;
    bool bPreviousForced = false;
    bool bFormatUpdated = false;
    NeoStrRect previousRC = {};

    size_t pTextLen = 0;
    size_t previousFlag = -1;

    wchar_t* pRawText = nullptr;
    wchar_t* pText = nullptr;

    std::vector<StrPos> strPos;

    CharSize* pCharSizeArr = nullptr;

    bool bChildShake = false;

    unsigned short shakeTimer = 0;
    mutable RandGenerator shakeRandom{-SHAKE_RANDOM_RANGE, SHAKE_RANDOM_RANGE};

    // original position of character (not affected by shake), relative to non-border offset start
    // CharPos must be calculated in Render as align command may change position
    CharPos* pCharPosArr = nullptr;
    CharPos previousCharPos = {};

    long rcWidth = 0;
    long rcHeight = 0;

    long totalWidth = 0;
    long totalHeight = 0;

    long startY = 0;

    std::wstring notAtStart = L"!%),.:;>?]}¢¨°·ˇˉ―‖’”…‰′″›℃∶、。〃〉》」』】〕〗〞︶︺︾﹀﹄﹚﹜﹞！＂％＇），．：；？］｀｜｝～￠";
    std::wstring notAtEnd = L"$([{£¥·‘“〈《「『【〔〖〝﹙﹛﹝＄（．［｛￡￥";

    CharSize defaultCharSz;

    //------------
    // format zone
    //------------
public:
    using ControlParams = std::vector<std::wstring_view>;

private:
    using TriggerRect = std::pair<size_t, NeoStrRect>;
    std::vector<TriggerRect> triggerRect;
public:
    void GetTriggerRect() {
        triggerRect.clear();
        std::vector<size_t> validIndex;

        for (size_t triggerIdx = 0; triggerIdx < triggerFormat.size(); triggerIdx++) {
            const auto& trigger = triggerFormat[triggerIdx];
            if (!trigger.pCharPosArr) continue;
            validIndex.clear();

            auto GetChar = [&] (size_t index) {
                return pText[trigger.startWithNewLine + index];
                };
            auto ChangeLine = [] (wchar_t curChar) {
                return curChar == L'\r' || curChar == L'\n';
                };

            const auto available = pTextLen - static_cast<size_t>(trigger.pCharPosArr - pCharPosArr);
            const auto length = (std::min)(trigger.triggerLength, available);
            for (size_t idx = 0; idx < length; idx++) {
                const auto curChar = GetChar(idx);
                if (ChangeLine(curChar)) { continue; }

                validIndex.emplace_back(idx);
            }

            long previousCharX = LONG_MIN;

            long minY = LONG_MAX;
            long maxY = -1;

            while (!validIndex.empty()) {
                for (size_t index = 0; index < validIndex.size(); index++) {
                    const auto idx = validIndex[index];
                    const auto& charPos = trigger.pCharPosArr[idx];
                    const auto& charSize = trigger.pCharSizeArr[idx];
                    auto UpdateSize = [&] () {
                        minY = (std::min)(minY, charPos.y);
                        maxY = (std::max)(maxY, charPos.y + charSize.height);
                    };

                    if (previousCharX >= charPos.x ) {
                        const auto& startCharPos = trigger.pCharPosArr[validIndex.front()];

                        const auto lastCharIndex = validIndex[index == 0
                            ? validIndex.size() - 1
                            : index - 1];
                        const auto& lastCharPos = trigger.pCharPosArr[lastCharIndex];
                        const auto& lastCharSize = trigger.pCharSizeArr[lastCharIndex];

                        if (minY == LONG_MAX && maxY == -1) { UpdateSize(); }

                        triggerRect.emplace_back(triggerIdx,
                            NeoStrRect{ startCharPos.x, minY,
                                lastCharPos.x + lastCharSize.width, maxY });

                        minY = LONG_MAX;
                        maxY = -1;

                        const auto start = validIndex.begin();
                        const auto end = index == 0
                            ? validIndex.end()
                            : validIndex.begin() + (index - 1);

                        if(start == end) {
                            validIndex.erase(start);
                        }
                        else {
                            validIndex.erase(start, end);
                        }

                        break;
                    }

                    UpdateSize();
                    previousCharX = charPos.x;
                }
            }
        }
    }

    inline size_t OverlapTrigger(int x, int y, const wchar_t* pTriggerName = nullptr) {
        const auto it = std::ranges::find_if(triggerRect, [&] (const TriggerRect& triggerRect) {
            const auto& [triggerIdx, rect] = triggerRect;
            const bool bInside = x > rect.left && x< rect.right
                && y>rect.top && y < rect.bottom;
            const bool bNameMatch = pTriggerName != nullptr
                ? StrEqu(pTriggerName, triggerFormat[triggerIdx].triggerName.c_str())
                : true;

            return bInside && bNameMatch;
        });

        if (it == triggerRect.end()) { return static_cast<size_t>(-1); }

        return it->first;
    }

    // no protection, you should use the index return from OverlapTrigger
    inline const FormatTrigger& GetCurrentTrigger(size_t index) {
        return this->triggerFormat[index];
    }

private:
    static inline bool CheckMatch(const wchar_t wChar, const std::wstring& data) {
        for (auto& wChartoCheck : data) {
            if (wChartoCheck == wChar) {
                return true;
            }
        }

        return false;
    }

    inline bool NotAtStart(const wchar_t wChar) const {
        return CheckMatch(wChar, notAtStart);
    }

    inline bool NotAtEnd(const wchar_t wChar) const {
        return CheckMatch(wChar, notAtEnd);
    }

    // return the number of char should escape for new line
    // 0 if not new line
    inline size_t IsNewLine(const wchar_t& cur, const wchar_t& next) const {
        if (cur == L'\r' && next == L'\n') { return NEWLINE_CRLF; }
        if (cur == L'\n') { return NEWLINE_LF; }

        return NEWLINE_NON;
    }

    static int GetStartPosX(long width, long available, std::uint32_t align) {
        if (align & NeoStrAlign::Center) return (available - width) / 2;
        if (align & NeoStrAlign::Right) return available - width;
        return 0;
    }

    int GetStartPosY(long height, long available) const {
        if (dwDTFlags & NeoStrAlign::VerticalCenter) {
            const auto offset = bVerticalAlignOffset ? metrics.descent + metrics.externalLeading : 0;
            return (available - (height - offset)) / 2;
        }
        if (dwDTFlags & NeoStrAlign::Bottom) return available - height;
        return 0;
    }

public:
    NeoStrCore(NeoStrRenderer& renderer, NeoStrAdapter& adapter, WordBreakHandler& words,
        const NeoStrFontStyle& font, std::uint32_t argb, std::uint32_t flags,
        NeoStrFormatDefinitions* definitions = nullptr)
        : renderer(renderer), adapter(adapter), words(words), initialFont(font),
          formats(definitions ? *definitions : localFormats), dwTextColor(argb), metrics(renderer.Metrics(font)) {
        SetAlign(flags, false);
        strPos.reserve(20);
        // non-stack based
        this->triggerFormat.reserve(DEFAULT_FORMAT_RESERVE);
        this->triggerRect.reserve(DEFAULT_FORMAT_RESERVE);

        this->tagFormat.reserve(DEFAULT_FORMAT_RESERVE);
        this->remarkFormat.reserve(DEFAULT_FORMAT_RESERVE);
        this->iConFormat.reserve(DEFAULT_FORMAT_RESERVE);

        defaultCharSz = renderer.Measure(DEFAULT_CHARACTER, initialFont);
    }

    NeoStrCore(const NeoStrCore&) = delete;
    NeoStrCore& operator=(const NeoStrCore&) = delete;

    ~NeoStrCore() {
        delete[] pRawText;
        delete[] pText;
        delete[] pCharSizeArr;
        delete[] pCharPosArr;
    }

    inline void CopyProperties(const NeoStrCore* pCopy) {
        this->SetAlign(pCopy->dwDTFlags, pCopy->bVerticalAlignOffset);
        this->SetSpace(pCopy->nRowSpace, pCopy->nColSpace);
        this->SetTabProperties(pCopy->tabContext.tabSize, pCopy->GetTabEm());

        this->SetIConOffset(pCopy->iConDisplay.iConOffsetX, pCopy->iConDisplay.iConOffsetY);
        this->SetIConScale(pCopy->iConDisplay.iConScale);
        this->SetIConResample(pCopy->iConDisplay.iConResample);

        this->SetRemarkOffset(pCopy->remarkDisplay.remarkOffsetX, pCopy->remarkDisplay.remarkOffsetY);

    }

    int GetFontSize(int points) const { return renderer.PointHeight(points); }

    inline CharSize GetDefaultCharSize() const {
        return this->defaultCharSz;
    }

    inline void SetShakeTimer(const unsigned short shakeTimer) {
        this->shakeTimer = shakeTimer;
    }

    inline bool GetShakeUpdateState() const {
        return this->bShake || this->bChildShake;
    }

    inline double GetShakeOffset(const FormatShake& shakeFormat, size_t totalChar) const {
        const double shakeOffset = (totalChar - shakeFormat.start) * shakeFormat.shakeControl.charOffset
            + this->shakeTimer * shakeFormat.shakeControl.timerCoef;

        return shakeOffset;
    }

    inline void GetShakePosition(const ShakeControl& shakeControl, const double timer, float& x, float& y, const CharSize* charSz) const {
        const auto t = (std::numbers::pi * timer) / 180;

        switch (shakeControl.shakeType)
        {
        case ShakeType::ShakeType_None: {
            break;
        }
        case ShakeType::ShakeType_X: {
            x = float(x + shakeControl.amplitude * charSz->width * sin(t));

            break;
        }
        case ShakeType::ShakeType_Y: {
            y = float(y + shakeControl.amplitude * charSz->height * sin(t));

            break;
        }
        case ShakeType::ShakeType_Random: {
            const auto randomX = shakeRandom.Generate() / (1.0 * SHAKE_RANDOM_RANGE);
            const auto randomY = shakeRandom.Generate() / (1.0 * SHAKE_RANDOM_RANGE);

            const auto wa = shakeControl.amplitude * charSz->width;
            const auto ha = shakeControl.amplitude * charSz->height;

            x = float(x + wa * randomX);
            y = float(y + ha * randomY);

            break;
        }
        default:
            break;
        }
    }

    inline void SetRemarkOffset(const float remarkOffsetX = 0, const float remarkOffsetY = 0) {
        this->remarkDisplay.remarkOffsetX = remarkOffsetX;
        this->remarkDisplay.remarkOffsetY = remarkOffsetY;
    }

    inline void SetIConOffset(const float iConOffsetX = 0, const float iConOffsetY = 0) {
        this->iConDisplay.iConOffsetX = iConOffsetX;
        this->iConDisplay.iConOffsetY = iConOffsetY;
    }

    inline void SetIConScale(const float iConScale = 1.0) {
        this->iConDisplay.iConScale = iConScale;
    }

    inline void SetIConResample(const bool iConResample=false){
        this->iConDisplay.iConResample = iConResample;
    }

    void SetArgb(std::uint32_t color) {
        const auto bColorChanged = this->dwTextColor != color;

        if (bColorChanged && !this->colorFormat.empty()) {
            // no color format, update default
            if (this->colorFormat.size() == 1) {
                this->colorFormat.at(0).color = color;
            }
            // has color format, update format
            // a full refresh is needed as there are diff commands
            else {
                this->GetFormat(this->pRawText, this->previousFlag, true);
            }
        }

        this->dwTextColor = color;
    }

    inline void SetBorderOffset(const unsigned short borderOffsetX, unsigned short borderOffsetY) {
        this->borderOffsetX = borderOffsetX;
        this->borderOffsetY = borderOffsetY;
    }

    // set row/col space
    inline void SetSpace(const int nRowSpace = 0, const int nColSpace = 0) {
        this->nRowSpace = nRowSpace;
        this->nColSpace = nColSpace;
    }

    inline void SetAlign(const std::uint32_t dwAlign, const bool bVerticalAlignOffset) {
        this->dwDTFlags = dwAlign;
        this->bVerticalAlignOffset = bVerticalAlignOffset;
    }

    // add rectangle on each char, for debug
    inline void SetDrawRectangle(const bool bRectangle) {
        this->bDrawRectangle = bRectangle;
    }

private:
    struct TabContext {
        // settings
        int tabSize = 4;
        wchar_t spaceChar = CHAR_SPACE;

        // context
        int curWidth = 0;
        CharSize spaceCharSize = {};

        inline void UpdateSpaceChar(wchar_t spaceChar) {
            this->spaceChar = spaceChar;
        }

        inline void UpdateContext(int curWidth, CharSize spaceCharSize) {
            this->curWidth = curWidth;
            this->spaceCharSize = spaceCharSize;
        }

        // TODO handle case of end of line
        inline CharSize GetTabCharSize() const {
            // tab size depend on space size
            const auto actualTabSize = tabSize * spaceCharSize.width;
            CharSize tabCharSize = { actualTabSize, spaceCharSize.height };

            const auto div = static_cast<double>(curWidth) / actualTabSize;
            const auto floor =static_cast<int>(std::floor(div));
            const auto ceil = static_cast<int>(std::ceil(div));

            // if not enough, make it enough
            if(floor != ceil) {
                tabCharSize.width = ceil * actualTabSize - curWidth;
            }
            // if enough, return default size
            else {

            }

            return tabCharSize;
        }
    };

    TabContext tabContext;

public:
    inline void SetTabProperties(int tabSize = 4, bool bEM = false) {
        tabContext.tabSize = tabSize;
        tabContext.spaceChar = bEM
            ? CHAR_EMSPACE
            : CHAR_SPACE;
    }

    inline bool GetTabEm() const {
        return tabContext.spaceChar == CHAR_EMSPACE;
    }

    inline const wchar_t* GetRawText() const {
        return this->pRawText;
    }

    inline const wchar_t* GetText() const {
        return this->pText;
    }

private:
    bool TextValid(const wchar_t* str, size_t* length, bool allowEmpty = false) const {
        *length = str ? wcslen(str) : 0;
        return *length && (allowEmpty || words.NotEmpty(str));
    }

public:
    bool DefineFormat(std::wstring_view expression) {
        return formats.DefineFormat(expression);
    }

    inline void GetFormat(const wchar_t* pStr
        , const size_t flags = FORMAT_IGNORE_DEFAULTFLAG
        , bool bForced = false      // force refresh
        , const size_t operation = 0
        , const size_t operationParam = 0) {
        // ------------
        // check validity & skip
        // ------------

        this->bTextValid = true;
        this->bPreviousForced = bForced;
        this->bFormatUpdated = false;

        size_t pInputLen = 0;

        if (!TextValid(pStr, &pInputLen)) {
            this->bTextValid = false;

            return;
        }

        if (operation != 0) {
            bForced = true;
        }

        if (!bForced
            && this->pRawText != nullptr && StrEqu(pStr, this->pRawText)
            && flags == previousFlag && previousFormatRevision == formats.Revision()) {
            return;
        }

        previousFlag = flags;
        previousFormatRevision = formats.Revision();
        bFormatUpdated = true;

        // won't copy if this->pRawText is input
        if (this->pRawText != pStr) {
            delete[] this->pRawText;
            this->pRawText = nullptr;

            this->pRawText = new wchar_t[pInputLen + 1];
            // if valid, len = wcslen(pStr), copy directly without memset to '\0'
            memcpy(pRawText, pStr, sizeof(wchar_t) * (pInputLen + 1));
        }

        delete[] this->pText;
        this->pText = nullptr;

        this->pText = new wchar_t[pInputLen + 1];
        memset(pText, 0, sizeof(wchar_t) * (pInputLen + 1));

        delete[] pCharPosArr;
        pCharPosArr = nullptr;
        triggerRect.clear();
        remarks.clear();
        bChildShake = false;
        NeoStrFormatParser parser(*this, initialFont, dwTextColor, dwDTFlags,
            [this](int points) { return GetFontSize(points); },
            [this](ControlParams& params) { return adapter.ResolveIcon(params); }, formats);
        parser.Parse(pRawText, pInputLen, pText, flags, operation, operationParam);
        remarks.resize(remarkFormat.size());
        bTextValid = TextValid(pText, &pTextLen, flags & FORMAT_IGNORE_AllowEmptyCharStringAfterFormatParsing);
    }

private:
    template<typename Format>
        requires std::is_base_of_v<FormatBasic, Format>
    struct IteratorHandler {
    private:
        using IT = decltype(static_cast<std::vector<Format>*>(nullptr)->begin());

    public:
        std::vector<Format>* pVector = nullptr;
        IT it;

        IteratorHandler(std::vector<Format>& vector) {
            pVector = &vector;
            it = vector.begin();
        }

        inline IT GetInit() {
            return pVector->begin();
        }

        inline bool End() {
            return it == pVector->end();
        }

        inline void Forward(size_t position, const auto& callback) {
            if (it != pVector->end() && position >= it->start) {
                callback(it);

                ++it;
            }
        }

        inline void ForwardWithNewLine(size_t position, const auto& callback) {
            if (it != pVector->end() && position >= it->startWithNewLine) {
                callback(it);

                ++it;
            }
        }

        inline void UpdateIt(size_t start) {
            while (it != pVector->end() && it->start <= start) {
                ++it;
            }

            --it;
        }
    };

public:
    inline CharPos CalculateRange(const NeoStrRect* pRc) {
        const bool bRectNotChanged = pRc->bottom == previousRC.bottom
            && pRc->top == previousRC.top
            && pRc->left == previousRC.left
            && pRc->right == previousRC.right;

        // skip calculate
        if (!this->bFormatUpdated && bRectNotChanged) {
            return previousCharPos;
        }

        previousRC = *pRc;

        this->strPos.clear();

        if (!this->bTextValid) {
            return { this->defaultCharSz.width / 2,this->defaultCharSz.height / 2 };
        }

        delete[] this->pCharSizeArr;
        this->pCharSizeArr = nullptr;

        pCharSizeArr = new CharSize[pTextLen + 1];

        this->rcWidth = pRc->right - pRc->left;
        this->rcHeight = pRc->bottom - pRc->top;

        this->totalWidth = 0;
        this->totalHeight = 0;

        size_t pCharStart = 0;
        long maxWidth = 0;

        bool bNegColSpace = nColSpace < 0;
        bool bNegRowSpace = nRowSpace < 0;

        bool bInWord = false;
        size_t wordBreakStart = -1;
        size_t wordBreakStartWidth = -1;

        size_t notAtStartCharPos = -1;
        bool bPunctuationSkip = false;

        auto fontItHandler = IteratorHandler(this->fontFormat);
        auto localFont = fontItHandler.GetInit()->style;

        for (size_t pChar = 0; pChar < pTextLen; ) {
            bool bNewLineBegin = true;

            bool newLine = false;       // newline
            size_t newLineChrCount = 0;
            bool skipLine = false;      // current line only has /r/n
            bool bNewLineHandled = false;

            long curWidth = 0;
            long curHeight = 0;

            pCharStart = pChar;

            // ignore all empty contents followed in the end of line
            auto EscapeEmpty = [&]() {
                while (true) {
                    auto curChar = (pText + pChar)[0];
                    auto nextChar = (pText + pChar)[1];

                    if (curChar == L'\0') {
                        break;
                    }

                    if (words.NotEmpty(curChar)) {
                        break;
                    }

                    if (const auto escLen = IsNewLine(curChar, nextChar); escLen != NEWLINE_NON) {
                        pChar += escLen;

                        break;
                    }

                    pChar += 1;
                }
            };

            while (true) {
                auto pCurChar = pText + pChar;

                auto curChar = pCurChar[0];
                auto nextChar = pCurChar[1];

                fontItHandler.ForwardWithNewLine(pChar, [&] (const auto& fontIt) {
                    localFont = fontIt->style;
                });

                // word break
                auto bCurWordBreak = words.WordBreak(curChar);

                auto InWord = [&] () {
                    bInWord = true;

                    wordBreakStart = pChar;
                    wordBreakStartWidth = curWidth;
                    };

                auto OutWord = [&] () {
                    bInWord = false;

                    //wordBreakStart = -1;
                    //wordBreakStartWidth = -1;
                    };

                auto WB_AbleToNextLine = [&] () {return (curWidth - wordBreakStartWidth) < (size_t)rcWidth; };
                auto WB_Backword = [&] () {
                    pChar = wordBreakStart;
                    curWidth = wordBreakStartWidth;

                    OutWord();
                    };

                if (bCurWordBreak && !bInWord) {
                    InWord();
                }

                if (!bCurWordBreak && bInWord) {
                    OutWord();
                }

                // size
                auto getCharSize = [&] () {
                    if (curChar != CHAR_TAB) [[likely]] {
                        return renderer.Measure(curChar, localFont);
                    }
                    else {
                        // update context
                        tabContext.UpdateContext(curWidth,
                            renderer.Measure(tabContext.spaceChar, localFont));
                        return tabContext.GetTabCharSize();
                    }
                };

                pCharSizeArr[pChar] = getCharSize();
                auto charSz = &pCharSizeArr[pChar];

                curWidth += charSz->width;
                curHeight = (std::max)(curHeight, charSz->height);

                bNewLineHandled = false;

                // handle new line state and add pointer
                auto HandleNewLine = [&] (const size_t escLen) {
                    newLine = true;
                    newLineChrCount = escLen;
                    skipLine = (pChar == pCharStart);
                    bNewLineHandled = true;

                    if ((notAtStartCharPos + 1) == pChar) {
                        bPunctuationSkip = true;
                    }

                    pChar += escLen;
                };

                if (curWidth > rcWidth) {
                    const bool bTooNarrow = charSz->width > rcWidth;

                    if (bTooNarrow) {
                        if (const auto escLen = IsNewLine(curChar, nextChar); escLen != NEWLINE_NON) {
                            HandleNewLine(escLen);

                            break;
                        }
                        else {
                            pChar += 1;

                            break;
                        }
                    }

                    // word break
                    if (bInWord) {
                        // next line
                        if (WB_AbleToNextLine()) {
                            WB_Backword();

                            break;
                        }
                        // word is longer than line, do nothing
                        else {

                        }
                    }

                    // punctuation
                    auto pPreviousChar = pText + pChar - 1;
                    auto PreviousChar = pPreviousChar[0];

                    auto previousCharSz = &pCharSizeArr[pChar - 1];

                    auto CanRewindWidth = [&] () {
                        return curWidth - (previousCharSz->width + nColSpace + charSz->width) > 0;
                    };
                    auto RewindWidth = [&] () {
                        curWidth -= charSz->width;
                        curWidth -= nColSpace;
                    };
                    auto Punc_Backward = [&]() {
                        // unable to get back
                        if (pChar == pCharStart) {
                            return;
                        }

                        if (words.WordBreak(PreviousChar)) {
                            if (WB_AbleToNextLine()) {
                                WB_Backword();
                            }

                            return;
                        }

                        if (!CanRewindWidth()) {
                            return;
                        }

                        pChar--;

                        RewindWidth();
                        curWidth -= previousCharSz->width;
                    };

                    // only one, merge to current line
                    if (NotAtStart(curChar)) {
                        notAtStartCharPos = pChar;

                        // more than one, both move to next line
                        if (NotAtStart(nextChar)) {
                            Punc_Backward();

                            break;
                        }
                    }
                    else {
                        if (NotAtEnd(PreviousChar)) {
                            Punc_Backward();
                        }
                        else {
                            RewindWidth();
                        }

                        break;
                    }
                }

                if (const auto escLen = IsNewLine(curChar, nextChar); escLen != NEWLINE_NON) {
                    HandleNewLine(escLen);

                    break;
                }

                pChar++;

                if ((pText + pChar)[0] == L'\0') {
                    break;
                }

                if (pChar > pTextLen) {
                    break;
                }

                curWidth += nColSpace;
            }

            if (!skipLine) {
#ifdef _DEBUG
                std::wstring strLeft(pText + pChar);
#endif // _DEBUG

                if (!bNewLineHandled) {
                    EscapeEmpty();
                }

#ifdef _DEBUG
                std::wstring strEscaped(pText + pChar);
#endif // _DEBUG

                auto end = (std::min)(pChar, pTextLen) - newLineChrCount;

                if (end <= pCharStart) {
                    end = pCharStart;
                }

                // totalWidth not used
                totalWidth = curWidth;

                this->strPos.emplace_back(StrPos {
                    pCharStart,         // start
                    end,                // end
                    end - pCharStart,   // length
                    curWidth,           // width
                    curHeight,          // height;
                    0,                  // x
                    totalHeight,        // y
                    });

#ifdef _DEBUG
                std::wstring strLine(pText + pCharStart, end - pCharStart);
#endif // _DEBUG

                maxWidth = curWidth != 0
                    ? (std::max)(maxWidth, curWidth - nColSpace)
                    : maxWidth;
            }

            if (!bPunctuationSkip) {
                // empty line (skipLine == true) also need to add height
                // ...unless it's following a 'not at start' punctuation
                totalHeight += (curHeight + nRowSpace);
            }
            else {
                bPunctuationSkip = false;
            }
        }

        // fix empty (e.g., \r\n only) string crash
        if (strPos.empty()) {
            return CharPos{};
        }

        const auto& lastStrPos = strPos.back();
        const auto lastCharSize = &pCharSizeArr [lastStrPos.start + lastStrPos.length - 1];

        this->startY = GetStartPosY(totalHeight - nRowSpace, rcHeight);

        // last char pos
        previousCharPos = CharPos{
            GetStartPosX(lastStrPos.width, rcWidth, dwDTFlags) - lastCharSize->width / 4
                + lastStrPos.width + (lastCharSize->width / 2),
            startY + lastStrPos.y + (lastCharSize->height / 2),
            // if render by this size, space is not enough
            maxWidth + nColSpace,
            totalHeight
        };

        return previousCharPos;
    }

    struct RenderOptions {
        // ------------
        // visable ratio
        // ------------

        // let character be displayed gradually
        // displayed char / total char
        // 1.0 -> display all
        // should between 0.0 ~ 1.0
        double visibleRatio = 1.0;

        // if alpha is included, E.g., 10 char, display 5
        // not included: 5 / 10 = 0.5, display 5 chars
        // included: (4 * 255 + 125) / 10 * 255 = 0.45, display 4 char
        // last with 50% extra transparency
        bool bIncludeAlpha = true;

        // Characters that need to render
        size_t textLen = 0;
        size_t renderCharCount = 0;

        constexpr static std::uint8_t MaxAlpha = 255;

        inline size_t GetRenderCharCount(size_t textLen) {
            this->textLen = textLen;
            renderCharCount = static_cast<size_t>(std::ceil(visibleRatio * textLen));

            return renderCharCount;
        }

        inline std::uint8_t GetRenderCharAlpha(size_t curChar) const {
            if (!bIncludeAlpha) { return MaxAlpha; }

            const auto opaqueRatio = static_cast<double>(curChar + 1) / textLen;

            if (opaqueRatio < visibleRatio) { return MaxAlpha; }

            const auto alpha = MaxAlpha * (1 - (opaqueRatio - visibleRatio) * textLen);

            return static_cast<std::uint8_t>(alpha);
        }

        // ------------
        // clip
        // ------------

        // clip: don't render character that out of screen
        bool bClip = false;
        // clip to object: don't render character that out of object
        bool bClipToObject = false;
        // char clipped during rendering
        bool bCharClipped = false;

        // render size: the frame size
        NeoStrRect renderRect = { 0,0,65535,65535 };

        // clip: don't render character that out of screen
        inline void SetClip(const bool bClip, const int renderWidth, const int renderHeight) {
            this->bClip = bClip;
            this->renderRect = { 0,0,renderWidth,renderHeight };
        }
        // clip to object: don't render character that out of object
        inline void SetClipToObject(const bool bClip) {
            this->bClipToObject = bClip;
        }

        // rect has part inside render rect
        inline bool RectInside(const NeoStrRect& rect) const {
            return (rect.left < renderRect.right
                && rect.right > renderRect.left
                && rect.top < renderRect.bottom
                && rect.bottom > renderRect.top);
        }

        inline bool ClipChar(int objectX, int objectY,
            const int charX, const int charY, const CharSize* charSz) {
            if (!this->bClip) { return false; }
            if (this->bClipToObject) { objectX = 0; objectY = 0; }

            const auto bRet = !RectInside({ objectX + charX,
                objectY + charY,
                objectX + charX + charSz->width,
                objectY + charY + charSz->height });

            this->bCharClipped |= bRet;

            return bRet;
        }

        // A remark can override character placement inside the active frame.
        using PositionCallback = std::function<bool(const CharSize*, CharPos*, float&, float&)>;
        PositionCallback positionCallback;

        // ------------
        // tag callbacks
        // ------------
    private:
        // trigger custom tag callback when rendering
        using TagCallback = std::function<void(const std::wstring&, const std::vector<std::wstring>&)>;

    public:
        // only index lager than this will be triggered
        size_t tagCallbackIndex = static_cast<size_t>(-1);
        TagCallback tagCallback = nullptr;

        inline void UpdateTagCallback(const TagCallback& tagCallback) {
            this->tagCallback = tagCallback;
        }

        // update to current raw text length
        inline bool UpdateTagCallbackIndex(const NeoStrCore* pNeoStr) {
            if (pNeoStr == nullptr) { return false; }

            const auto rawTextLen = [&] ()->size_t {
                const auto pRawText = pNeoStr->GetRawText();

                if (pRawText == nullptr) { return 0; }

                // index start from 0
                const auto len = wcslen(pRawText) - 1;

                return len;
            }();

            const bool bChanged = this->tagCallbackIndex != rawTextLen;
            this->tagCallbackIndex = rawTextLen;

            return bChanged;
        }
    };

    bool RenderPerChar(const NeoStrRect* rc, RenderOptions& opt) {
        if (!bTextValid) return false;
        const auto width = rc->right - rc->left;
        opt.bCharClipped = false;
        if (opt.bClipToObject) opt.SetClip(true, width, rc->bottom - rc->top);
        if (!renderer.Begin(width + borderOffsetX * 2, totalHeight + borderOffsetY * 2)) return false;
        RenderInto(rc, opt);
        if (!renderer.Submit(adapter)) return false;
        DrawIcons();
        adapter.Finish();
        return true;
    }

protected:
    bool HasText() const { return bTextValid; }
    int BorderX() const { return borderOffsetX; }
    int BorderY() const { return borderOffsetY; }
    long StartY() const { return startY; }

    // Nested remarks reuse the same renderer and never start or submit a frame.
    void RenderInto(const NeoStrRect* pRc, RenderOptions& opt) {
        if (!bTextValid) return;
        auto* positions = new CharPos[pTextLen + 1]{};
        delete[] pCharPosArr;
        pCharPosArr = positions;
        rcWidth = pRc->right - pRc->left;
        rcHeight = pRc->bottom - pRc->top;
        opt.GetRenderCharCount(pTextLen);
        for (auto& item : remarkFormat) item.validLength = 0;
        for (auto& item : triggerFormat) item.pCharPosArr = nullptr;
        for (auto& item : iConFormat) item.visible = false;
        DrawText(pRc, opt);
        GetTriggerRect();
        if (opt.tagCallback) {
            for (const auto& tag : tagFormat) {
                if (!opt.tagCallbackIndex || tag.rawStart > opt.tagCallbackIndex)
                    opt.tagCallback(tag.callbackName, tag.callbackParams);
            }
        }
        DrawRemarks(opt);
    }

private:
    void DrawText(const NeoStrRect* pRc, RenderOptions& opt) {
        std::uint32_t argb = dwTextColor;
        size_t totalChar = 0;

        // non-stack based
        auto triggerItHandler = IteratorHandler(this->triggerFormat);

        auto remarkItHandler = IteratorHandler(this->remarkFormat);
        auto iConItHandler = IteratorHandler(this->iConFormat);

        // stack based
        auto charOffsetDisplay = this->charOffsetDisplay;
        auto charOffsetItHandler = IteratorHandler(this->charOffsetFormat);
        auto formatAlign = this->dwDTFlags;
        auto alignItHandler = IteratorHandler(this->alignFormat);
        auto colorItHandler = IteratorHandler(this->colorFormat);
        auto fontItHandler = IteratorHandler(this->fontFormat);

        auto shakeItHandler = IteratorHandler(this->shakeFormat);
        auto localShakeFormat = this->bShake
            ? *shakeItHandler.GetInit()
            : FormatShake();

        // update timer if shake or child shake
        if (this->GetShakeUpdateState()) { shakeTimer++; }

        // ------------
        // render & calculate position of each char
        // ------------
        for (auto& curStrPos : this->strPos) {
#ifdef _DEBUG
            std::wstring str(pText + curStrPos.start, curStrPos.length);
#endif // _DEBUG

            CharSize* charSz = nullptr;

            // ---------
            // update iterator
            // ---------

            // stack based
            alignItHandler.Forward(totalChar, [&] (const auto& alignIt) {
                formatAlign = alignIt->dwDTFlags;
            });

            int x = GetStartPosX(curStrPos.width, rcWidth, formatAlign);

            for (size_t curChar = 0; curChar < curStrPos.length; curChar++, totalChar++) {
                auto offset = curStrPos.start + curChar;
                if (offset >= opt.renderCharCount) {
                    return;
                }

                // get char size
                auto pCurChar = pText + offset;
                charSz = &pCharSizeArr[offset];

                // ---------
                // update iterator
                // ---------

                // stack based
                charOffsetItHandler.Forward(totalChar, [&] (const auto& charPosIt) {
                    charOffsetDisplay = charPosIt->charOffsetDisplay;
                });

                const double charOffsetX = charOffsetDisplay.charOffsetX * static_cast<double>(charSz->width);
                const double charOffsetY = charOffsetDisplay.charOffsetY * static_cast<double>(charSz->height);

                // corrected position (no border offset)
                const double displayX = x + charOffsetX;
                const double displayY = curStrPos.y + charOffsetY;

                // position relative to object left top
                pCharPosArr[offset] = CharPos{ static_cast<long>(displayX),
                                                static_cast<long>(this->startY + displayY),
                                                0,0 };

                const auto& curCharPos = pCharPosArr[offset];

                // position relative to bitmap for rendering
                auto positionX = static_cast<float>(displayX + this->borderOffsetX);
                auto positionY = static_cast<float>(displayY + this->borderOffsetY);

                // update position
                if (opt.positionCallback != nullptr) {
                    if (!opt.positionCallback(charSz, &pCharPosArr[offset], positionX, positionY)) {
                        return;
                    }
                }

                // ---------
                // update iterator
                // ---------

                // stack based
                colorItHandler.Forward(totalChar, [&] (const auto& colorIt) {
                    argb = colorIt->color;
                });
                fontItHandler.Forward(totalChar, [&] (const auto& fontIt) {
                    renderer.SelectFont(fontIt->style);
                });
                shakeItHandler.Forward(totalChar, [&] (const auto& shakeIt) {
                    localShakeFormat = *shakeIt;
                });

                if (this->bShake) {
                    double shakeOffset = GetShakeOffset(localShakeFormat, totalChar);
                    GetShakePosition(localShakeFormat.shakeControl, shakeOffset, positionX, positionY, charSz);
                }

                // non-stack based
                triggerItHandler.Forward(totalChar, [&] (const auto& triggerIt) {
                    triggerIt->pCharSizeArr = &pCharSizeArr[offset];
                    triggerIt->pCharPosArr = &pCharPosArr[offset];
                });
                remarkItHandler.Forward(totalChar, [&] (const auto& remarkIt) {
                    remarkIt->pCharSizeArr = &pCharSizeArr[offset];
                    remarkIt->pCharPosArr = &pCharPosArr[offset];
                    remarkIt->validLength = (std::min)(opt.renderCharCount - offset, remarkIt->baseLength);
                });
                iConItHandler.Forward(totalChar, [&] (const auto& iConIt) {
                    // use updated position
                    iConIt->visible = true;
                    iConIt->x = static_cast<int>(positionX);
                    iConIt->y = static_cast<int>(positionY);
                });

                if (!opt.ClipChar(pRc->left, pRc->top,
                    curCharPos.x, curCharPos.y, charSz)) {
                    const std::uint32_t alpha = (argb >> 24) * opt.GetRenderCharAlpha(offset) / 255;
                    const auto tint = (argb & 0x00FFFFFFu) | (alpha << 24);
                    renderer.Draw(*pCurChar, positionX, positionY, tint,
                        bDrawRectangle ? charSz : nullptr);
                }

                x += (charSz->width + nColSpace);
            }
        }
    }

    void DrawRemarks(const RenderOptions& opt) {
        auto fontItHandler = IteratorHandler(fontFormat);
        auto colorItHandler = IteratorHandler(colorFormat);
        auto remarkDisplayItHandler = IteratorHandler(this->remarkDisplayFormat);

        RenderOptions remarkOpt = opt;
        // do not clip
        remarkOpt.SetClip(false, 65535, 65535);
        remarkOpt.SetClipToObject(false);
        // skip custom tag callback
        remarkOpt.UpdateTagCallback(nullptr);

        for (size_t index = 0; index < remarkFormat.size(); ++index) {
            auto& it = remarkFormat[index];
            auto& child = remarks[index];
            if (!it.validLength) continue;

            // update font & color
            fontItHandler.UpdateIt(it.start);
            colorItHandler.UpdateIt(it.start);
            remarkDisplayItHandler.UpdateIt(it.start);

            const auto& remarkDisplay = !remarkDisplayItHandler.End()
                ? remarkDisplayItHandler.it->remarkDisplay
                : this->remarkDisplay;

            auto remarkFont = fontItHandler.it->style;
            remarkFont.height /= 2;

            if (!child || child->initialFont != remarkFont) {
                child = std::make_unique<NeoStrCore>(renderer, adapter, words,
                    remarkFont, dwTextColor, dwDTFlags, &formats);
            }

            auto pRemarkNeoStr = child.get();
            pRemarkNeoStr->CopyProperties(this);
            pRemarkNeoStr->SetArgb(colorItHandler.it->color);
            pRemarkNeoStr->SetBorderOffset(this->borderOffsetX, this->borderOffsetY);

            pRemarkNeoStr->GetFormat(it.remark.c_str(),
                this->previousFlag | FORMAT_IGNORE_AllowEmptyCharStringAfterFormatParsing,
                // if parent is forced, then child is forced (original, operation is not handled)
                this->bPreviousForced);

            // render in infinite rect
            NeoStrRect rc = {0,0,65535,65535};
            if (!pRemarkNeoStr->bTextValid || !pRemarkNeoStr->pTextLen) continue;
            pRemarkNeoStr->CalculateRange(&rc);

            // calculate render coords
            const auto renderRatio = static_cast<double>(it.validLength) / it.baseLength;
            const auto remarkCharCount = pRemarkNeoStr->pTextLen;
            const auto renderCharCount = static_cast<size_t>(std::ceil(renderRatio * remarkCharCount));

            struct Position {
                float x = 0;
                float y = 0;
            };

            std::vector<Position> mainPositions(it.validLength);
            std::vector<Position> remarkPositions(renderCharCount);

            // get valid old positions
            for (size_t idx = 0; idx < mainPositions.size(); idx++) {
                auto pCharPos = &it.pCharPosArr[idx];
                auto pPos = &mainPositions[idx];

                pPos->x = static_cast<float>(pCharPos->x);
                pPos->y = static_cast<float>(pCharPos->y - this->startY);
            }

            // Todo handle line change, it's ignored in current version
            // in different lines -> not equal
            if (std::abs(mainPositions.rbegin()->y - mainPositions.begin()->y) > 1e-6) {
                continue;
            }

            // correct base char size
            // which is the mean value of all usable characters
            auto CorrectCharSize = [&] (const CharSize* pCharSizeSrc, size_t sz) {
                CharSize charSizeCorrect = { 0,0 };

                for (size_t idx = 0; idx < sz; idx++) {
                    auto pCharSize = &pCharSizeSrc[idx];

                    if (pCharSize == nullptr) {
                        pCharSize = &pRemarkNeoStr->defaultCharSz;
                    }

                    charSizeCorrect.width += pCharSize->width;
                    charSizeCorrect.height += pCharSize->height;
                }

                charSizeCorrect.width = static_cast<long>(static_cast<float>(charSizeCorrect.width) / static_cast<float>(sz));
                charSizeCorrect.height = static_cast<long>(static_cast<float>(charSizeCorrect.height) / static_cast<float>(sz));

                return charSizeCorrect;
            };

            // esitmate char size
            auto estimateBaseCharSize = mainPositions.empty()
                ? renderer.Measure(DEFAULT_CHARACTER, fontItHandler.it->style)
                : CorrectCharSize(it.pCharSizeArr, mainPositions.size());
            auto estimateRemarkCharSize = remarkPositions.empty()
                ? renderer.Measure(DEFAULT_CHARACTER, remarkFont)
                : CorrectCharSize(pRemarkNeoStr->pCharSizeArr, remarkPositions.size());

            // calculate position
            const auto baseWidth = estimateBaseCharSize.width * it.baseLength;
            const auto remarkWidth = (std::max)(baseWidth,
                estimateRemarkCharSize.width * remarkCharCount);
            const auto remarkCenterPos = mainPositions.begin()->x + baseWidth / 2.0;

            const auto remarkSize = static_cast<size_t>(std::ceil(static_cast<double>(remarkWidth) / remarkCharCount));

            // odd & even affects 0.5
            const auto remarkCenterIdx = static_cast<double>(remarkCharCount / 2) - 0.5 * (remarkCharCount % 2 == 0);  // NOLINT(bugprone-integer-division)

            for (size_t idx = 0; idx < remarkPositions.size(); idx++) {
                const auto distance = remarkCenterIdx - static_cast<long>(idx);
                auto& curPos = remarkPositions[idx];

                curPos.x = static_cast<float>(remarkCenterPos - static_cast<double>(distance) * remarkSize - estimateRemarkCharSize.width / 2.0);
                curPos.y = mainPositions.begin()->y;
            }

            auto remarkPosIt = remarkPositions.begin();

            // update ratio if not display all
            if (opt.visibleRatio < 1.0) {
                const auto ratio = static_cast<double>(opt.renderCharCount - it.start) / it.baseLength;
                remarkOpt.visibleRatio = std::clamp(ratio, 0.0, 1.0);
            }

            // overrider render, directly to parent
            remarkOpt.positionCallback =
                [&](const CharSize* pCharSize,
                CharPos* pCharPos,
                float& x, float& y) {
                    if (remarkPosIt == remarkPositions.end()) { return false; }
                    // get char pos offsets
                    const auto remarkX = x - static_cast<float>(pRemarkNeoStr->borderOffsetX);

                    const auto remarkOffset = static_cast<float>(pCharPos->x) - remarkX;
                    const auto remarkstartY = pRemarkNeoStr->startY;

                    // render position
                    x = remarkPosIt->x;
                    y = remarkPosIt->y;

                    // make enough space
                    y -= static_cast<float>(pCharSize->height);

                    // remark offset
                    x += remarkDisplay.remarkOffsetX * static_cast<float>(estimateBaseCharSize.width);
                    y += remarkDisplay.remarkOffsetY * static_cast<float>(estimateBaseCharSize.height);

                    // update char pos
                    pCharPos->x = static_cast<long>(x + remarkOffset);
                    pCharPos->y = static_cast<long>(y) + remarkstartY;

                    // add offset
                    x += static_cast<float>(this->borderOffsetX);
                    y += static_cast<float>(this->borderOffsetY);

                    ++remarkPosIt;

                    return true;
                };

            // shake timer need to be updated
            pRemarkNeoStr->SetShakeTimer(this->shakeTimer);
            pRemarkNeoStr->RenderInto(&rc, remarkOpt);

            // update shake state here, as child's child may shake
            this->bChildShake |= pRemarkNeoStr->GetShakeUpdateState();
        }

    }

    void DrawIcons() {
        auto fontItHandler = IteratorHandler(fontFormat);
        auto iConDisplayItHandler = IteratorHandler(iConDisplayFormat);
        for (const auto& it : iConFormat) {
            if (!it.visible) continue;
            fontItHandler.UpdateIt(it.start);
            iConDisplayItHandler.UpdateIt(it.start);
            const auto& style = fontItHandler.it->style;
            const auto charSize = renderer.Measure(DEFAULT_CHARACTER, style);
            const auto tm = renderer.Metrics(style);
            const auto& iConDisplay = iConDisplayItHandler.it->iConDisplay;

            const int width = static_cast<int>(charSize.width * iConDisplay.iConScale);
            const int height = static_cast<int>(charSize.height * iConDisplay.iConScale);
            const int x = static_cast<int>(iConDisplay.iConOffsetX * charSize.width
                + (static_cast<double>(charSize.width) - width) / 2 + charSize.width / 6.0);
            const int y = static_cast<int>(iConDisplay.iConOffsetY * charSize.width
                + (static_cast<double>(charSize.height) - height) / 2
                + (charSize.height - charSize.width) - tm.descent);
            adapter.DrawIcon(it.hImage, it.x + x, it.y + y, width, iConDisplay.iConResample);
        }
        for (size_t i = 0; i < remarks.size(); ++i) {
            if (remarkFormat[i].validLength && remarks[i]) remarks[i]->DrawIcons();
        }
    }

public:
    inline CharPos GetCharPos(const size_t pos) const {
        constexpr auto invalid = CharPos { -1, -1, -1, -1 };

        if (pCharPosArr == nullptr) {
            return invalid;
        }

        const size_t pTextLen = wcslen(pText);

        if (pTextLen == 0) {
            return invalid;
        }

        if (pTextLen <= pos) {
            return invalid;
        }

        return pCharPosArr[pos];
    }
};
