#pragma once
// Android 21-23 LP32 lacks fseeko64/ftello64 with _FILE_OFFSET_BITS=64.
// libc++ parses these names even for unused fstream methods. Reject positions
// outside stdio range. The shared FileSource uses lseek64 for large files.
#include <cstdio>
#include <cerrno>
#include <climits>
inline int fseeko(FILE* stream, off_t offset, int origin) {
    if (offset < LONG_MIN || offset > LONG_MAX) {
        errno = EOVERFLOW;
        return -1;
    }
    return fseek(stream, static_cast<long>(offset), origin);
}
inline off_t ftello(FILE* stream) { return ftell(stream); }
