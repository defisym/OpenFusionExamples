// Takes a scalable font with Latin outlines (e.g. Arial).
#include "NeoStrHarfBuzzBatch.h"
#include <cstdlib>

static void Check(bool pass) { if (!pass) std::abort(); }

int main(int argc, char** argv) {
    Check(argc == 2);
    auto* blob = hb_blob_create_from_file_or_fail(argv[1]);
    Check(blob != nullptr);
    int opens = 0;
    auto open = [&](const NeoStrFontStyle&, float& baseline) {
        ++opens;
        baseline = 24;
        return hb_face_create(blob, 0);
    };
    NeoStrHarfBuzzBatch batch;
    auto draw = [&](float x, char32_t ch, int size, std::uint32_t color) {
        batch.Begin();
        batch.SelectFont({U"Regular", size});
        batch.Draw(ch, x, 0, color);
        batch.Draw(U' ', x, 0, color);
    };
    draw(0, U'A', -30, 0xffffffff);
    Check(batch.Build(open) && batch.changed && batch.vertices.size() == 6);
    const auto first = batch.vertices.front();
    const auto length = batch.outlines.size();
    Check(length && length % 8 == 0 && first.offset == 0);
    draw(10, U'A', -30, 0x40302010);
    Check(batch.Build(open) && !batch.changed && opens == 1);
    Check(std::abs(batch.vertices[0].x - first.x - 10.f) < 0.001f);
    Check(batch.vertices[0].argb == 0x40302010);
    draw(10, U'A', -30, 0xffffffff);
    batch.SelectFont({U"Small", -14});
    batch.Draw(U'B', 40, 0, 0xffffffff);
    Check(batch.Build(open) && batch.changed && batch.vertices.size() == 12);
    Check(batch.vertices[6].offset * 8 == length && opens == 2);
    draw(10, U'B', -30, 0xffffffff);
    Check(batch.Build(open) && batch.changed && batch.vertices.size() == 6);
    draw(10, U'B', -15, 0xffffffff);
    Check(batch.Build(open) && batch.changed && opens == 4);
    draw(10, U'\U0010ffff', -15, 0xffffffff);
    Check(!batch.Build(open));
    draw(0, U'A', -15, 0xffffffff);
    Check(!batch.Build([](const auto&, float&) -> hb_face_t* { return nullptr; }));
    hb_blob_destroy(blob);
}
