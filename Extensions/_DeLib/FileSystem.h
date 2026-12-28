#pragma once

#include <algorithm>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>
#include <map>
#include <set>
#include <sstream>

namespace ofe::files {

// The package is immutable. Each lookup observes the current user files, so a
// write, reset or migration is immediately visible to every extension.
class FileSystem {
public:
    enum class Location { external, asset, user, missing };
    struct File {
        Location location;
        std::string logical;
        std::string path; // Relative asset name, absolute user file, or original external input.
        std::string packagedMD5; // Legacy version string, valid for the packaged bytes only.
    };

private:
    struct Entry {
        std::string logical, asset, md5;
        bool copyOnWrite;
    };
    std::map<std::string, Entry> records;
    std::map<std::string, std::string> stems;
    std::map<std::string, std::string> writable;
    std::set<std::string> directories;
    std::filesystem::path root;

    static std::string key(std::string value) {
        // Fold Windows-style ASCII path spelling without changing UTF-8 bytes.
        for (auto& c : value) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        return value;
    }

    static std::string utf8(const std::filesystem::path& path) {
        const auto bytes = path.u8string();
        return std::string(bytes.begin(), bytes.end());
    }

    static bool external(const std::string& s) {
        return !s.empty() && (s[0] == '/' || s[0] == '\\' || s.find("://") != s.npos
            || (s.size() >= 2 && s[1] == ':'));
    }

    static void valid(bool ok) {
        if (!ok) throw std::invalid_argument("Invalid OFE package index or relative path");
    }

    static std::string normalize(std::string path) {
        valid(!external(path) && path.find_first_of(":\t\n\r") == path.npos &&
              path.find('\0') == path.npos);
        std::replace(path.begin(), path.end(), '\\', '/');
        std::istringstream stream(path);
        std::string result, part;
        while (std::getline(stream, part, '/')) {
            if (part.empty() || part == ".") continue;
            if (part == "..") {
                valid(!result.empty());
                const auto end = result.rfind('/');
                result.resize(end == result.npos ? 0 : end);
            } else {
                if (!result.empty()) result += '/';
                result += part;
            }
        }
        return result;
    }

    std::string local(const std::string& logical) const {
        auto path = root / std::filesystem::u8path(logical);
        // Check existing parents, including dangling links at the leaf.
        for (auto cursor = path; cursor != root; cursor = cursor.parent_path()) {
            valid(!cursor.empty() && cursor != cursor.parent_path() && !std::filesystem::is_symlink(cursor));
        }
        return utf8(path);
    }

    static bool regular(const std::string& name) {
        return std::filesystem::is_regular_file(std::filesystem::u8path(name));
    }

    const Entry* lookup(const std::string& id) const {
        auto it = records.find(id);
        if (it != records.end()) return &it->second;
        auto alias = stems.find(id);
        return alias == stems.end() || alias->second.empty() ? nullptr : &records.at(alias->second);
    }

    std::string userName(const std::string& path) const {
        auto id = key(path);
        for (auto pos = id.rfind('/'); pos != id.npos; pos = pos ? id.rfind('/', pos-1) : id.npos) {
            const auto it = writable.find(id.substr(0, pos));
            if (it != writable.end()) return it->second + path.substr(pos);
        }
        return {};
    }

    void addDirectory(std::string id) {
        while (!id.empty()) {
            directories.insert(id);
            auto slash = id.rfind('/');
            if (slash == id.npos) break;
            id.resize(slash);
        }
    }

public:
    FileSystem(const std::string& index, std::filesystem::path userRoot)
        : root(std::filesystem::absolute(userRoot).lexically_normal()) {
        if (root.filename().empty() && root != root.root_path()) root = root.parent_path();
        std::istringstream input(index);
        std::string line;
        valid(std::getline(input, line) && line == "OFE-FILES-1");
        while (std::getline(input, line)) {
            std::istringstream fields(line);
            std::string mode, name, asset, md5;
            valid(std::getline(fields, mode, '\t') && std::getline(fields, name, '\t') &&
                  !name.empty() && normalize(name) == name);
            const auto id = key(name);
            if (mode == "W") {
                valid(fields.eof() && writable.emplace(id, name).second);
                addDirectory(id);
                continue;
            }
            valid((mode == "R" || mode == "C") && std::getline(fields, asset, '\t') &&
                  std::getline(fields, md5) && md5.size() == 32 &&
                  md5.find_first_not_of("0123456789abcdef") == md5.npos &&
                  !asset.empty() && asset[0] == 'r' &&
                  asset.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789.") == asset.npos);
            valid(records.emplace(id, Entry{name, "ofe/content/" + asset, md5, mode == "C"}).second);
            const auto slash = id.rfind('/');
            if (slash != id.npos) addDirectory(id.substr(0, slash));
            const auto dot = id.rfind('.');
            if (dot != id.npos && dot > (slash == id.npos ? 0 : slash + 1)) {
                auto result = stems.emplace(id.substr(0, dot), id);
                if (!result.second) result.first->second.clear(); // Ambiguous names require an extension.
            }
        }
        for (const auto& item : records) valid(!directories.count(item.first));
    }

    // No manifest match outside a managed directory preserves the old runtime resolver.
    File resolve(const std::string& name, bool writing = false) const {
        if (external(name)) return {Location::external, name, name, {}};
        const auto path = normalize(name);
        const auto id = key(path);
        if (path.empty() || directories.count(id)) return {Location::missing, path, {}, {}};
        if (const Entry* e = lookup(id)) {
            if (e->copyOnWrite) {
                auto dest = local(e->logical);
                if (writing || regular(dest)) return {Location::user, e->logical, dest, {}};
            }
            if (writing) return {Location::missing, e->logical, {}, {}};
            return {Location::asset, e->logical, e->asset, e->md5};
        }
        const auto dynamic = userName(path);
        if (!dynamic.empty()) return {Location::user, dynamic, local(dynamic), {}};
        if (directories.count(id.substr(0, id.find('/'))) || stems.count(id))
            return {Location::missing, path, {}, {}};
        return {Location::external, name, name, {}};
    }

    std::string writePath(const std::string& name) const {
        const auto dest = resolve(name, true);
        if (dest.location != Location::user) return {};
        std::filesystem::create_directories(std::filesystem::u8path(dest.path).parent_path());
        return dest.path;
    }

    bool exists(const std::string& name) const {
        const auto file = resolve(name);
        return file.location == Location::asset || (file.location == Location::user && regular(file.path));
    }

    bool isDirectory(const std::string& name) const {
        const auto path = normalize(name);
        return path.empty() || directories.count(key(path)) ||
            (!userName(path).empty() && std::filesystem::is_directory(std::filesystem::u8path(local(userName(path)))));
    }

    std::vector<std::string> list(const std::string& folder) const {
        const auto dir = key(normalize(folder));
        const std::string prefix = dir.empty() ? "" : dir + "/";
        std::map<std::string, std::string> names;
        for (const auto& item : records)
            if (item.first.compare(0, prefix.size(), prefix) == 0) names.emplace(item.first, item.second.logical);
        for (const auto& mount : writable) {
            if (!dir.empty() && mount.first != dir && mount.first.find(prefix) != 0 &&
                dir.find(mount.first + "/") != 0) continue;
            auto base = std::filesystem::u8path(local(mount.second));
            if (!std::filesystem::is_directory(base)) continue;
            for (const auto& entry : std::filesystem::recursive_directory_iterator(base)) {
                if (entry.is_symlink() || !entry.is_regular_file()) continue;
                const auto path = normalize(utf8(entry.path().lexically_relative(root)));
                const auto id = key(path);
                if (id.compare(0, prefix.size(), prefix) == 0) names.emplace(id, path);
            }
        }
        std::vector<std::string> out;
        for (const auto& item : names) out.push_back(item.second);
        return out;
    }

    bool remove(const std::string& name) const {
        const auto dest = resolve(name, true);
        if (dest.location != Location::user || !regular(dest.path)) return false;
        return std::filesystem::remove(std::filesystem::u8path(dest.path));
    }
};

} // namespace ofe::files
