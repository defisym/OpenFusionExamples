#pragma once

#include <algorithm>
#include <filesystem>
#include <vector>

// An explicit file may use any name. Assets encrypted by the host can
// also have arbitrary extensions. Do not descend into unrelated folders.
inline std::vector<std::filesystem::path> NeoStrFontFiles(
    const std::filesystem::path& input, bool encrypted = false) {
    namespace fs = std::filesystem;
    std::error_code ec;
    if (fs::is_regular_file(input, ec)) return {input};
    if (ec || !fs::is_directory(input, ec)) return {};

    std::vector<fs::path> files;
    for (fs::directory_iterator it(input, ec), end; !ec && it != end; it.increment(ec)) {
        if (!fs::is_regular_file(it->symlink_status(ec))) continue;
        const auto& path = it->path();
        if (!encrypted) {
            auto ext = path.extension().u8string();
            for (auto& c : ext) if (c >= u8'A' && c <= u8'Z') c += u8'a' - u8'A';
            if (ext != u8".ttf" && ext != u8".otf" && ext != u8".ttc" && ext != u8".otc") continue;
        }
        files.push_back(path);
    }
    std::sort(files.begin(), files.end());
    return files;
}
