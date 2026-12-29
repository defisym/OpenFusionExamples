#include "Definition.h"
#ifdef _WIN32
#include "Events.h"
#endif
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

static void check(bool result, const char* label) {
    if (!result) throw std::runtime_error(label);
}

int main(int argc, char** argv) {
    check(argc == 2, "Example directory required");
    Split s;
    s.InitRegex(L"\r?\n", LR"(^\s*$|#begin.*)", LR"((\/\*(.|[\r\n])*?\*\/)|(\/\/[^\r\n]*))",
                LR"(^(\s*)|(\s*)$)", LR"(^(;|#jmp).*)");
    GlobalData app;
    const std::filesystem::path examples(argv[1]);
    auto read = [&](const char* name, bool unicode) {
#ifdef _WIN32
        check(s.LoadFile((examples/name).wstring(), L"", unicode), "Windows LoadFile");
#else
        std::ifstream in(examples/name, std::ios::binary);
        s.SetUnicode(unicode);
        check(s.LoadData(std::string(std::istreambuf_iterator<char>(in), {})), "LoadData");
#endif
        app.split(s, true);
    };
    read("Test_UTF8.asc", true);
    auto lines = *s.GetSplitVec();
    check(lines.size() == 10 && lines[5] == L"mobile suit gundam", "MFA split/indent");
    check(lines[7] == L"\u6447\u66f3\u767e\u5408" && lines[8] == L"\u3086\u308b\u3086\u308a", "CJK");
    check(s.GetKeyWordPos(0) == 0 && s.GetNextKeyWordPos(1) == 9, "keyword lines");
    read("Test_UTF8.asc", true);
    check(app.data.size() == 1 && lines == *s.GetSplitVec(), "cache hit");
#ifndef _WIN32
    read("Test_ANSI.asc", false);
    check(*s.GetSplitVec() == lines, "CP936");
#endif
#if defined(_WIN32) && !defined(_WIN64)
    // Produce ciphertext with the actual Win32 writer, then use the mobile ABI.
    Encryption writer;
    constexpr auto key = L"\u5267\u672c\U0001f511";
    check(writer.OpenFile((examples/"Test_UTF8.asc").c_str()), "Win32 input");
    writer.GenerateKey(key);
    check(writer.Encrypt(), "Win32 writer");
    const std::string_view bytes(reinterpret_cast<const char*>(writer.GetOutputData()), writer.GetOutputDataLength());
    check(splitter::loadBytes(s, bytes, key, true), "mobile decryption");
    s.SplitData();
    check(*s.GetSplitVec() == lines, "Win32 encrypted script parity");
#endif
    read("Test_Pic.asc", true);
    s.GetAllSubString(LR"(([^=:]+\.(png|jpg|jpeg|bmp)))");
    check(s.GetSubStringSize() == 7, "MFA image list");
    s.GetAllSubString(L"abc", L"(?=.)|$");
    check(s.GetSubStringSize() == 4 && s.GetSubStringPos(L"abc", L"$", -1) == 3, "zero width");
    check(s.GetSubStringPos(L"a12a34", L"\\d+", -1) == 4, "last match");
    auto replace = [](const std::wstring& token) -> std::optional<std::wstring> {
        if (token == L"<LocalCode>") return L"EN";
        if (token == L"<LocalCodeDisplayName_EN>") return L"English";
        return std::nullopt;
    };
    const auto input = L"<Keep><LocalCodeDisplayName_<LocalCode>>";
    for (bool repeat : {false, true}) {
        auto result = splitter::replaceEach(input, L"(<)([^<>]+?)(>)", s.GetRegexFlag(), repeat, replace);
        check(result == (repeat ? L"<Keep>English" : L"<Keep><LocalCodeDisplayName_EN>"), "replace pass");
        check(splitter::replaceEach(L"a", L"(?=a)|$", s.GetRegexFlag(), repeat, replace) == L"a", "empty token");
    }
    std::cout << "StringSplitter core tests passed\n";
}
