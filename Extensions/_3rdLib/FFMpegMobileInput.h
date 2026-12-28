#pragma once

#include "FFMpeg.h"
#include <string_view>
extern "C" {
#include <libavutil/avstring.h>
}

namespace ofe::mobile {

// Apply only to direct network input, before playback and decoder fallback.
// Timestamp interleaving can issue a Range request per packet when MP4 tracks
// occupy distant parts of the file. Let MOV read packets in file order.
inline void configureNetworkInput(FFMpegOptions& options, std::string_view url) {
    constexpr std::string_view scheme = "https://";
    constexpr std::string_view extension = ".mp4";
    const auto path = url.substr(0, url.find_first_of("?#"));
    if (path.size() < scheme.size() + extension.size() ||
        av_strncasecmp(path.data(), scheme.data(), scheme.size()) != 0 ||
        path.find('/', scheme.size()) == std::string_view::npos) return;

    const auto suffix = path.substr(path.size() - extension.size());
    if (av_strncasecmp(suffix.data(), extension.data(), extension.size()) == 0)
        options.demuxerOptions.try_emplace("interleaved_read", "0");
}

} // namespace ofe::mobile
