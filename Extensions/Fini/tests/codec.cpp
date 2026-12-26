#include "test_support.h"

int main() {
    fini::State state(fini::writeDocument);
    auto original = std::string("[Mixed]\r\nvalue = 中文 😀\r\nnum=1.00000\r\n");
    state.load(original);

    for (bool zipped : {false, true}) {
        auto encoded = fini::encode(state.save(), zipped);
        auto decoded = fini::decode(encoded, zipped);
        requireValid(decoded == state.save(), "Base64 roundtrip");
    }
    requireValid(fini::base64("hello") == "aGVsbG8=", "Base64 known answer");
    requireValid(fini::unbase64("AAECA/8=") == std::string("\0\1\2\3\xff", 5), "Base64 binary known answer");
    rejects([] { fini::unbase64("bad"); });
    rejects([] { fini::unbase64("ab=="); });
    requireValid(fini::decode(fini::encode("", true), true).empty(), "Compressed empty INI");
    requireValid(fini::decode("eJyLdozlqrA1NOUCAAxeAik=", true) == "[A]\nx=15\n", "Legacy zlib data");

    rejects([] { fini::decompress(""); });
    rejects([] { fini::decompress("invalid"); });
    auto zipped = fini::compress(std::string(100000, 'a'));
    requireValid(fini::decompress(zipped) == std::string(100000, 'a'), "High compression ratio");
    rejects([&] { fini::decompress(zipped.substr(0, zipped.size() - 1)); });
}
