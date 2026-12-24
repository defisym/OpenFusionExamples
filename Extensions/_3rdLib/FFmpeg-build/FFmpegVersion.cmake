# Track stable builds within this major. The remaining values are the offline fallback.
set(OFE_FFMPEG_MAJOR "9")
set(OFE_FFMPEG_VERSION "9.1")
set(OFE_FFMPEG_VARIANT "lgpl-shared")
set(OFE_FFMPEG_RELEASE "autobuild-2026-12-23-18-57")
set(OFE_FFMPEG_BUILD "n9.1-58-gdc3fa0e87b")
set(OFE_FFMPEG_REPOSITORY "defisym/FFmpeg-Builds-Win32")
set(OFE_FFMPEG_SHA256 "48e5681eaf94811528cb5510af28ff5ecd57d6d8e0e979fa792302ee763fe3ac")

# Corresponding upstream source for every platform. Android builds this release
# with its NDK; the Windows SHA256 above pins the separately packaged Win32 SDK.
set(OFE_FFMPEG_SOURCE_SHA256 "0ac7c9b9806b58eda00a528dcba316a2f33d291d949438900efa811d04b051bd")
