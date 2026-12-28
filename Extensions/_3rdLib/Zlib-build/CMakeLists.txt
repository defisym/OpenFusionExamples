cmake_minimum_required(VERSION 3.22...3.31)
project(FiniZlib LANGUAGES C)

include(FetchContent)
set(ZLIB_BUILD_SHARED OFF)
set(ZLIB_BUILD_TESTING OFF)
set(ZLIB_INSTALL OFF)

FetchContent_Declare(zlib
    URL https://codeload.github.com/madler/zlib/tar.gz/refs/tags/v1.3.2
    URL_HASH SHA256=b99a0b86c0ba9360ec7e78c4f1e43b1cbdf1e6936c8fa0f6835c0cd694a495a1
)
FetchContent_MakeAvailable(zlib)

# Give the Visual Studio project stable paths across configurations.
configure_file("${zlib_SOURCE_DIR}/zlib.h" include/zlib.h COPYONLY)
configure_file("${zlib_BINARY_DIR}/zconf.h" include/zconf.h COPYONLY)
set_target_properties(zlibstatic PROPERTIES
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib/$<CONFIG>"
    OUTPUT_NAME zlib
    DEBUG_POSTFIX ""
)
