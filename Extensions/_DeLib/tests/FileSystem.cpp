#include "../PackageIO.h"
#include <iostream>

using namespace ofe::files;
namespace fs = std::filesystem;

static void require(bool ok) {
    if (!ok) throw std::runtime_error("FileSystem test failed");
}

int main(int argc, char** argv) {
    require(argc == 3);
    const fs::path bundle(argv[1]), root(argv[2]);
    fs::create_directories(root);
    const auto index = readAll(*openRead(bundle / "ofe/files.tsv"));
    const FileSystem files(index, root);
    const auto assets = [&](const std::string& path) { return openRead(bundle / path); };
    const auto read = [&](const std::string& name) { return readAll(*openRead(files, name, assets)); };

    require(files.isDirectory("Data\\ui") && files.isDirectory("savings"));
    require(files.list("data/UI").size() == 3);
    require(read("Data\\chars\\..\\ui\\TITLE") == "image");
    require(read("data/chars/title.png") == "character");
    require(!files.exists("data/UI/ambiguous"));
    require(!files.exists("data/UI/no-such-name"));
    require(files.writePath("data/UI/title.png").empty());
    require(files.writePath("savings/_Global/Definition").empty());
    require(!files.remove("data/ui/title"));
    require(files.resolve("https://host/test").location == FileSystem::Location::external);
    require(files.resolve("C:\\old\\embedded").location == FileSystem::Location::external);

    auto target = files.writePath("Settings\\settings.ini");
    require(!target.empty() && !fs::exists(target));
    require(read("settings/settings.ini") == "default");
    require(!files.resolve("settings/settings.ini").packagedMD5.empty());
    writeAll(target, "changed");
    require(read("Settings/SETTINGS.INI") == "changed");
    require(files.resolve("settings/settings.ini").packagedMD5.empty());
    require(files.remove("settings/settings.ini"));
    require(read("settings/settings.ini") == "default");
    copy(files, "savings/_Global/Definition", "savings/Slot1/Main.sav", assets);
    require(read("savings\\Slot1\\Main.sav") == "seed");
    require(files.isDirectory("savings/Slot1"));
    require(files.list("savings").size() == 2);
    require(files.remove("savings/Slot1/Main.sav"));
    require(!files.exists("savings/Slot1/Main.sav"));
    copy(files, "data/UI/Title.PNG", "data/dialogue/_External/example.asc", assets);
    require(read("data\\dialogue\\_External\\example.asc") == "image");
    require(files.list("data/dialogue").size() == 1);
    require(files.writePath("data/dialogue/other.asc").empty());
    for (const auto& bad : {"../out", "savings/../../out", "savings/a:b", "savings/./../../../b"}) {
        try { files.writePath(bad); require(false); } catch (const std::invalid_argument&) {}
    }
    for (const auto& bad : {"", "bad\n", "OFE-FILES-1\nW\t../escape\n",
                             "OFE-FILES-1\nR\ta\t../bad\t123\n"}) {
        try { FileSystem invalid(bad, root); require(false); } catch (const std::invalid_argument&) {}
    }
    std::cout << "Package resolution, copy-on-write, save and reset passed\n";
}
