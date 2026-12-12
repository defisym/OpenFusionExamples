# Update this file with OFE when selecting a new FFmpeg SDK.
set(OFE_FFMPEG_VERSION "9.0")
set(OFE_FFMPEG_VARIANT "lgpl-shared")
set(OFE_FFMPEG_RELEASE "autobuild-2026-12-01-01-06")
set(OFE_FFMPEG_BUILD "n9.0.3-1-g968749fb26")
set(OFE_FFMPEG_REPOSITORY "defisym/FFmpeg-Builds-Win32")
set(OFE_FFMPEG_SHA256 "d8c47072cbec84bc995ed89f23aeb2c2979ac6ab21b925ac7a92370e21629cf0")

# Corresponding upstream source for every platform. Android builds this release
# with its NDK; the Windows SHA256 above pins the separately packaged Win32 SDK.
set(OFE_FFMPEG_SOURCE_SHA256 "d97647ace36a307f17ba2bca052d68937487bed8682e1eb9b6737076a9c442b7")
