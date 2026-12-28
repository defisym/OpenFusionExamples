#include "test_support.h"

int main() {
    requireValid(fini::packPosition(-1, 42) == "/////yoAAAA=", "Win32 position vector");
    requireValid(fini::unpackPosition("/////yoAAAA=") == std::array<int32_t, 2>{-1, 42},
                 "Win32 position decode");
    rejects([] { fini::unpackPosition("AA=="); });
    fini::Values values{0x80000001u, {-42, 15.25}, {u"你好 😀", u""}};
    auto encoded = fini::packValues(values);
    auto restored = fini::unpackValues(encoded, 2, 2);
    requireValid(restored.flags == values.flags && restored.numbers == values.numbers &&
                     restored.strings == values.strings,
                 "Win32 CValue/UTF16 object state");
    auto bytes = fini::unbase64(encoded);
    requireValid(bytes.size() == 50, "Win32 4-byte flags,16-byte values,UTF16LE");
    requireValid(static_cast<unsigned char>(bytes[0]) == 1 && static_cast<unsigned char>(bytes[3]) == 128,
                 "Flags LE");
    rejects([&] { fini::unpackValues(encoded, 3, 2); });
    rejects([&] { fini::unpackValues(encoded.substr(4), 2, 2); });

    const auto smaller = fini::unpackValues(encoded, 2, 1);
    requireValid(smaller.flags == values.flags && smaller.numbers == values.numbers &&
                     smaller.strings.size() == 1 && smaller.strings.front() == values.strings.front(),
                 "Ignore surplus saved strings");

    const auto larger = fini::unpackValues(encoded, 2, 3);
    requireValid(larger.strings == values.strings, "Do not invent missing strings");

    const auto truncated = fini::base64(bytes.substr(0, bytes.size() - 1));
    rejects([&] { fini::unpackValues(truncated, 2, 2); });

    const auto infinity = std::numeric_limits<double>::infinity();
    const auto nan = std::bit_cast<double>(uint64_t{0x7ff8000000000042});
    const auto special = fini::Values{0, {infinity, -infinity, nan}, {}};

    const auto packed = fini::packValues(special);
    const auto unpacked = fini::unpackValues(packed, special.numbers.size(), 0);
    requireValid(fini::packValues(unpacked) == packed, "Preserve infinity signs and NaN payload");
}
