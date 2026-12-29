#pragma once

#include "FileAccess.h"
#include "FileSystem.h"

namespace ofe::files {

// The platform owns access to the package. Android can supply a bounded file
// descriptor, Apple a bundle URL, and host tools a directory of staged bytes.
template<class OpenAsset>
Source openRead(const FileSystem& files, const std::string& name, OpenAsset openAsset) {
    const auto file = files.resolve(name);
    if (file.location == FileSystem::Location::user)
        return openRead(std::filesystem::u8path(file.path));
    checkFile(file.location == FileSystem::Location::asset, Failure::io, "Missing resource");
    auto result = openAsset(file.path);
    checkFile(bool(result), Failure::io, "Missing package data");
    return result;
}

// For small documents such as save templates. Read the input before opening
// the destination, including when resetting a user copy of the same file.
template<class OpenAsset>
void copy(const FileSystem& files, const std::string& from, const std::string& to, OpenAsset openAsset) {
    const auto dest = files.writePath(to);
    checkFile(!dest.empty(), Failure::argument, "Invalid destination");
    const auto data = readAll(*openRead(files, from, openAsset));
    writeAll(std::filesystem::u8path(dest), data);
}

} // namespace ofe::files
