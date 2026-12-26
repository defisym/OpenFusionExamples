#pragma once

#include <chrono>
#include <filesystem>
#include <fstream>

// Use a private temporary directory and the caller's installed fonts.
struct NeoStrFontFolder {
    std::filesystem::path path;
    explicit NeoStrFontFolder(const std::filesystem::path& font) {
        namespace fs = std::filesystem;
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = fs::temp_directory_path() / ("neostr-fonts-" + std::to_string(stamp));
        Check(fs::create_directory(path));
        Check(fs::create_directory(path / "nested"));
        Check(fs::copy_file(font, path / u8"\u5B57.TtF"));
        Check(fs::copy_file(font, path / "copy.ttf"));
        Check(fs::copy_file(font, path / "other.dat"));
        Check(fs::copy_file(font, path / "nested/child.otf"));
        std::ofstream(path / "broken.otf") << "OTTO";
        std::ofstream(path / "invalid.ttc") << "ttcf12345678";
    }
    ~NeoStrFontFolder() {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
};
