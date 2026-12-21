#pragma once

// Android resolves Fusion handles in Java before JNI. Only the iOS event
// adapter needs a runtime object to translate names in Objective-C++.
#if defined(_WIN32)
namespace ofe::files {

template<class Path>
inline constexpr const Path& localPath(Path& path) noexcept {
    return path;
}

inline constexpr const wchar_t* localPath(const wchar_t* path) noexcept {
    return path;
}

inline constexpr const wchar_t* writePath(const wchar_t* path) noexcept {
    return path;
}

}
#elif defined(__APPLE__) && defined(__OBJC__)
#include "../iOS/Files/FusionFiles.h"

namespace ofe::files {

using apple::localPath;
using apple::writePath;
using apple::read;

}
#endif
