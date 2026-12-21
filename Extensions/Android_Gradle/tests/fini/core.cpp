#include "IniStorage.h"
#include <iostream>
using fini::requireValid;
namespace fini {
inline std::string read(const std::string& path, const std::string& key) {
    auto data=ofe::files::readAll(*ofe::files::openRead(path));
    return key.empty() ? data : crypt(data, key, false);
}
} // namespace fini

template <class F> void rejects(F f) {
    bool caught = false;
    try {
        f();
    } catch (const std::exception&) {
        caught = true;
    }
    requireValid(caught, "Expected failure");
}
int main() {
    fini::State failed([](auto&, const auto&, const auto&) { throw std::runtime_error("disk full"); });
    failed.load("[empty]\n[other]\nx=1\n");
    failed.copySection("empty", "dest", true);
    requireValid(failed.modified && !failed.hasSection("empty"), "Deleting an empty section is a change");
    failed.enableAutoSave("old", "");
    rejects([&] { failed.beginFile("new", ""); });
    requireValid(failed.path=="old" && failed.modified && failed.hasSection("other"), "Failed flush retains document and target");
    fini::State state(fini::writeDocument);
    requireValid(!state.hasSection("A"), "Uninitialized section");
    requireValid(!state.hasItem("A", "B"), "Uninitialized item");
    requireValid(state.save().empty(), "Uninitialized save");
    state.assign("Section", "Item", "你好 🌍");
    requireValid(state.get("section", "ITEM") == "你好 🌍", "INI case/UTF8");
    requireValid(state.modified, "Set modified");
    state.assign("Section", "float", "-15.2");
    requireValid(std::abs(state.number("SECTION", "float") + 15.2) < 0.00001, "Float");
    state.assign("Section", "text", "nonnumeric");
    requireValid(state.number("Section", "text") == 0, "Nonnumeric");
    requireValid(state.number("missing", "none") == 0, "Missing number");
    state.copySection("Section", "Copy", false);
    requireValid(state.get("Copy", "Item") == "你好 🌍", "Copy");
    state.erase("Copy", "Item");
    requireValid(!state.hasItem("Copy", "Item"), "Delete item");
    state.erase("Copy", "");
    requireValid(!state.hasSection("Copy"), "Delete section");
    auto snapshot = state.names();
    state.release();
    requireValid(!snapshot.empty(), "Owned iteration snapshot");
    auto original = std::string("[Mixed]\r\nvalue = 中文 😀\r\nnum=1.00000\r\n");
    state.load(original);

    state.copySection("Mixed", "Mixed", false);
    requireValid(!state.modified, "Copy to self leaves the document clean");

    state.copySection("Mixed", "mixed", true);
    requireValid(!state.modified && state.get("Mixed", "value") == "中文 😀", "Case-only move keeps source");

    fini::State other(fini::writeDocument);
    other.load(state.save());
    requireValid(other.get("mixed", "VALUE") == "中文 😀", "Save/load");
    for (bool zipped : {false, true}) {
        auto encoded = fini::encode(state.save(), zipped);
        auto decoded = fini::decode(encoded, zipped);
        requireValid(decoded == state.save(), "Base64 roundtrip");
    }
    requireValid(fini::base64("hello") == "aGVsbG8=", "Base64 known answer");
    requireValid(fini::unbase64("AAECA/8=") == std::string("\0\1\2\3\xff", 5), "Base64 binary known answer");
    rejects([] { fini::unbase64("bad"); });
    rejects([] { fini::unbase64("ab=="); });
    requireValid(fini::decode(fini::encode("", true), true).empty(), "Compressed empty INI");
    requireValid(fini::decode("eJyLdozlqrA1NOUCAAxeAik=", true) == "[A]\nx=15\n", "Legacy zlib data");

    rejects([] { fini::decompress(""); });
    rejects([] { fini::decompress("invalid"); });
    auto zipped = fini::compress(std::string(100000, 'a'));
    requireValid(fini::decompress(zipped) == std::string(100000, 'a'), "High compression ratio");
    rejects([&] { fini::decompress(zipped.substr(0, zipped.size() - 1)); });
    requireValid(fini::packPosition(-1, 42) == "/////yoAAAA=", "Win32 position vector");
    requireValid(fini::unpackPosition("/////yoAAAA=") == std::array<int32_t, 2>{-1, 42},
                 "Win32 position decode");
    rejects([] { fini::unpackPosition("AA=="); });
    fini::Values values{0x80000001u, {-42, 15.25}, {u"你好 😀", u""}};
    auto encoded = fini::packValues(values);
    auto restored = fini::unpackValues(encoded, 2, 2);
    requireValid(restored.flags == values.flags && restored.numbers == values.numbers &&
                     restored.strings == values.strings,
                 "Win32 CValue/UTF16 object state");
    auto bytes = fini::unbase64(encoded);
    requireValid(bytes.size() == 50, "Win32 4-byte flags,16-byte values,UTF16LE");
    requireValid(static_cast<unsigned char>(bytes[0]) == 1 && static_cast<unsigned char>(bytes[3]) == 128,
                 "Flags LE");
    rejects([&] { fini::unpackValues(encoded, 3, 2); });
    rejects([&] { fini::unpackValues(encoded.substr(4), 2, 2); });

    const auto smaller = fini::unpackValues(encoded, 2, 1);
    requireValid(smaller.flags == values.flags && smaller.numbers == values.numbers &&
                     smaller.strings.size() == 1 && smaller.strings.front() == values.strings.front(),
                 "Ignore surplus saved strings");

    const auto larger = fini::unpackValues(encoded, 2, 3);
    requireValid(larger.strings == values.strings, "Do not invent missing strings");

    const auto truncated = fini::base64(bytes.substr(0, bytes.size() - 1));
    rejects([&] { fini::unpackValues(truncated, 2, 2); });

    const auto infinity = std::numeric_limits<double>::infinity();
    const auto nan = std::bit_cast<double>(uint64_t{0x7ff8000000000042});
    const auto special = fini::Values{0, {infinity, -infinity, nan}, {}};

    const auto packed = fini::packValues(special);
    const auto unpacked = fini::unpackValues(packed, special.numbers.size(), 0);
    requireValid(fini::packValues(unpacked) == packed, "Preserve infinity signs and NaN payload");

    state.localizeFrom("[zh]\n中文 😀 = 本地文本\n");
    state.language = "zh";
    requireValid(state.get("mixed", "value") == "本地文本", "Localization");
    state.language = "missing";
    requireValid(state.get("mixed", "value") == "中文 😀", "Localization fallback");
    std::string plain = "[数据]\r\n值=你好 😀\r\n", key = "密码/😀/long-key";
    requireValid(fini::crypt(fini::crypt(plain, key, true), key, false) == plain,
                 "Shared encryption Unicode password");
    // Independent existing asset fixture verifies exact historical ciphertext reuse.
    auto root = std::filesystem::path(__FILE__).parent_path() / "../../..";
    auto asset = root / "NeoPic/ToInstall/Files/Examples/NeoPic";
    auto encrypted = asset / "Test_Encrypt.dat", jpeg = asset / "Test_Origin.jpg";
    if (std::filesystem::exists(encrypted) && std::filesystem::exists(jpeg)) {
        auto cipher = fini::read(encrypted.string(), "");
        auto clear = fini::read(jpeg.string(), "");
        requireValid(fini::crypt(cipher, "12345678ABCDEFGH", false) == clear,
                     "Existing Windows encrypted asset");
        requireValid(fini::crypt(clear, "12345678ABCDEFGH", true) == cipher, "Exact Windows ciphertext");
    } else
        throw std::runtime_error("Missing existing asset fixture");
    auto path = std::filesystem::temp_directory_path() / "fini-port-test.ini";
    struct Cleanup {
        std::filesystem::path p;
        ~Cleanup() { std::filesystem::remove(p); }
    } cleanup{path};
    fini::State file(fini::writeDocument);
    file.enableAutoSave(path.string(), key);
    file.assign("A", "B", "first");
    file.load("[Other]\nitem=value\n");
    fini::State saved(fini::writeDocument);
    saved.beginFile(path.string(), key);
    fini::loadBytes(*saved.ini, fini::read(path.string(), ""), key);
    requireValid(saved.get("A", "B") == "first", "Auto save before replacement");
    saved.assign("A", "B", "updated");
    saved.beginFile(path.string(), key);
    fini::loadBytes(*saved.ini, fini::read(path.string(), ""), key);
    requireValid(saved.get("A", "B") == "updated", "Auto save before reading same file");
    auto missing = path.string() + ".missing";
    rejects([&] {
        saved.beginFile(missing, key);
        fini::loadBytes(*saved.ini, fini::read(missing, ""), key);
    });
    requireValid(saved.ini && !saved.modified && saved.save().empty() && saved.path == missing,
                 "Windows resets and retargets before a failed open");
    saved.assign("A", "B", "changed");
    saved.release();
    requireValid(!std::filesystem::exists(missing), "Release does not save");
    saved.autoSave = false;
    saved.beginFile("ignored", "");
    requireValid(saved.path == missing, "Disabled auto save retains target");
    saved.assign("", "", "unused");
    requireValid(!saved.modified, "Empty keys do not modify the INI");
    saved.assign("A", "B", "first");
    rejects([&] { saved.loadEncoded("bad", true); });
    requireValid(saved.ini && !saved.hasSection("A") && !saved.modified, "Failed decode leaves a fresh INI");
    saved.enableAutoSave(path.string(), key);
    saved.assign("A", "B", "second");
    saved.release();
    saved.flush();
    requireValid(fini::read(path.string(), key).find("updated") != std::string::npos,
                 "Release suppresses auto save");
    std::cout << "PASS: shared INI, codecs, Win32 formats, existing ciphertext, lifecycle and errors\n";
}
