#pragma once

#include "MemBuf.h"
#include "Encryption/Core.h"

// Plugin-side glue only. DecryptReader remains an independent encryption
// component with no FFmpeg types, error codes or probing responsibilities.
class DecryptMemBuf final : public MemBuf {
public:
    explicit DecryptMemBuf(encryption::DecryptReader reader) : MemBuf(std::move(reader), std::in_place) {}
};
