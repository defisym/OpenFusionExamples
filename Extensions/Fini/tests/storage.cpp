#include "test_support.h"

namespace fini {
inline std::string read(const std::string& path, const std::string& key) {
    auto data=ofe::files::readAll(*ofe::files::openRead(path));
    return key.empty() ? data : crypt(data, key, false);
}
} // namespace fini

int main() {
    fini::State failed([](auto&, const auto&, const auto&) { throw std::runtime_error("disk full"); });
    failed.load("[empty]\n[other]\nx=1\n");
    failed.copySection("empty", "dest", true);
    requireValid(failed.modified && !failed.hasSection("empty"), "Deleting an empty section is a change");
    failed.enableAutoSave("old", "");
    rejects([&] { failed.beginFile("new", ""); });
    requireValid(failed.path=="old" && failed.modified && failed.hasSection("other"), "Failed flush retains document and target");

    std::string plain = "[数据]\r\n值=你好 😀\r\n", key = "密码/😀/long-key";
    requireValid(fini::crypt(fini::crypt(plain, key, true), key, false) == plain,
                 "Shared encryption Unicode password");
    // Independent existing asset fixture verifies exact historical ciphertext reuse.
    auto root = std::filesystem::path(__FILE__).parent_path() / "../..";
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
}
