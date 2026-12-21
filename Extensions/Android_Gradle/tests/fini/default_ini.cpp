// Exercise the same wide SimpleIni API used by the Windows extension on a host
// without the Fusion SDK. The converter is portable, not Win32's code page API.
#define SI_CONVERT_GENERIC
#define _UNICODE
#include "IniCore.h"
#ifdef NLOHMANN_JSON_VERSION_MAJOR
#error The shared Fini state must not depend on the JNI transport.
#endif
int main() {
    static_assert(std::is_same_v<fini::Document, CSimpleIniW>);
    static int writes = 0;
    fini::State state([](auto& doc, const auto& path, const auto& key) {
        fini::requireValid(path == L"old" && key == L"secret" && doc.SectionExists(L"copy"), "old target");
        ++writes;
    });
    state.enableAutoSave(L"old", L"secret");
    state.assign(L"section", L"key", L"你好");
    state.assignNumber(L"section", L"n", -15.25f);
    state.copySection(L"section", L"copy", true);
    fini::requireValid(!state.hasSection(L"section") && state.get(L"copy", L"key") == L"你好", "wide copy");
    fini::requireValid(state.number(L"copy", L"n") == -15.25f, "wide number");
    state.localizeFrom("[en]\n你好=hello\n");
    state.language = L"en";
    fini::requireValid(state.get(L"copy", L"key") == L"hello", "wide translation");
    auto bytes = state.save();
    state.beginFile(L"new", L"");
    fini::requireValid(writes == 1 && state.path == L"new" && !state.modified && state.ini, "load order");
    state.load(bytes);

    state.copySection(L"copy", L"COPY", true);
    fini::requireValid(!state.modified && state.hasItem(L"copy", L"key"), "wide case-only move");

    state.erase(L"copy", L"");
    fini::requireValid(!state.hasSection(L"copy"), "delete section");
    state.release();

    state.load("");
    state.loadEncoded("", false);
    state.loadEncoded(fini::encode("", true), true);
    state.localizeFrom("");
    fini::requireValid(state.ini && state.save().empty() && !state.modified, "empty INI is valid");

    const auto invalid = std::string("[A]\nx=\xff\n");
    const auto expectFailure = [](auto operation) {
        try {
            operation();
        } catch (const std::runtime_error&) {
            return;
        }

        throw std::runtime_error("Expected SimpleIni conversion failure");
    };

    expectFailure([&] { state.load(invalid); });
    expectFailure([&] { state.loadEncoded(fini::encode(invalid, false), false); });
    expectFailure([&] { state.loadEncoded(fini::encode(invalid, true), true); });
    expectFailure([&] { state.localizeFrom(invalid); });

    // Use the C locale converter to fail after writing an ASCII entry.
    state.reset();
    state.ini->SetUnicode(false);
    state.assign(L"A", L"first", L"ok");
    state.assign(L"A", L"second", L"中文");

    auto partial = std::string();
    fini::requireValid(state.ini->Save(partial) == SI_FAIL && partial.find("ok") != std::string::npos,
                       "SimpleIni left partial output");
    expectFailure([&] { state.save(); });

    state.release();
    state.flush();
    return writes == 1 ? 0 : 1;
}
