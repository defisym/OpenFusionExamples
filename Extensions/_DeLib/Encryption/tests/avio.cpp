#include "FFMpegAVIO.h"
#include "Encryption/Core.h"
#include "Encryption/KeyGen.h"
extern "C" {
#include <libavcodec/packet.h>
#include <libavformat/avformat.h>
#include <libavutil/mem.h>
}
#include <iostream>
#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while (false)
using namespace encryption;
class MemorySource final : public RandomAccessSource {
    Bytes bytes_;
public:
    std::uint64_t transferred = 0;
    bool fail = false;
    explicit MemorySource(Bytes bytes) : bytes_(std::move(bytes)) {}
    std::uint64_t size() const override { return bytes_.size(); }
    std::size_t read_at(std::uint64_t offset, Byte* output, std::size_t capacity) override {
        if (fail) throw std::runtime_error("Injected source failure");
        CHECK(offset <= bytes_.size());
        auto count = (std::min)(capacity, bytes_.size() - static_cast<std::size_t>(offset));
        if (count) std::memcpy(output, bytes_.data() + offset, count);
        transferred += count;
        return count;
    }
};
void word(Bytes& data, std::uint32_t value, int count) {
    while (count--) { data.push_back(static_cast<Byte>(value)); value >>= 8; }
}
// Consumer-side fixture: the player owns AVIO/probing, the reader only read/seek.
struct Demuxer {
    ofe::avio::Context io;
    AVFormatContext* format = nullptr;

    explicit Demuxer(const ofe::avio::Factory& create) : io(create()) {}

    ~Demuxer() {
        avformat_close_input(&format);
    }

    bool open(const AVInputFormat* type = nullptr) {
        if (!type) {
            if (av_probe_input_buffer2(io.get(), &type, "", nullptr, 0, 0) < 0) return false;
            CHECK(type && std::string(type->name) == "wav");
            CHECK(avio_tell(io.get()) == 0); // Probe bytes remain available to open/read.
        }
        format = avformat_alloc_context();
        if (!format) return false;
        format->iformat = type;
        format->pb = io.get();
        format->flags |= AVFMT_FLAG_CUSTOM_IO;
        return avformat_open_input(&format, nullptr, type, nullptr) >= 0;
    }
};
void demux(const ofe::avio::Factory& create, const Bytes& wav, std::uint32_t samples) {
    auto input = Demuxer(create);
    CHECK(input.open());
    auto* format = input.format;
    CHECK(avformat_find_stream_info(format, nullptr) >= 0);
    CHECK(format->nb_streams == 1 && format->streams[0]->codecpar->codec_id == AV_CODEC_ID_PCM_S16LE);
    CHECK(avio_size(format->pb) == static_cast<std::int64_t>(wav.size()));
    CHECK(avio_seek(format->pb, -1, SEEK_SET) < 0);
    CHECK(avio_seek(format->pb, (std::numeric_limits<std::int64_t>::max)(), SEEK_END) < 0);
    CHECK(av_seek_frame(format, 0, 0, AVSEEK_FLAG_BACKWARD) >= 0);
    const auto packet = std::unique_ptr<AVPacket, void(*)(AVPacket*)>(av_packet_alloc(),
        [](AVPacket* p) { av_packet_free(&p); });
    CHECK(packet != nullptr);
    std::size_t total = 0;
    while (av_read_frame(format, packet.get()) >= 0) {
        CHECK(total + packet->size <= samples * 2);
        CHECK(std::memcmp(packet->data, wav.data() + 44 + total, packet->size) == 0);
        total += packet->size;
        av_packet_unref(packet.get());
    }
    CHECK(total == samples * 2);
    CHECK(av_seek_frame(format, 0, 12000, AVSEEK_FLAG_BACKWARD) >= 0);
    CHECK(av_read_frame(format, packet.get()) >= 0 && packet->pts == 12000);
    av_packet_unref(packet.get());
    auto preview = Demuxer(create);
    CHECK(preview.open(format->iformat));
    CHECK(avformat_find_stream_info(preview.format, nullptr) >= 0);
    CHECK(av_read_frame(preview.format, packet.get()) >= 0);
    av_packet_unref(packet.get());
    CHECK(av_read_frame(format, packet.get()) >= 0 && packet->pts > 12000);
}

void seek_contract(const ofe::avio::Factory& create, const Bytes& plain) {
    auto input = create();
    const auto size = static_cast<std::int64_t>(plain.size());
    CHECK(input->seek(input->opaque, 7, SEEK_SET) == 7);
    CHECK(input->seek(input->opaque, 0, AVSEEK_SIZE | AVSEEK_FORCE) == size);
    CHECK(input->seek(input->opaque, 0, SEEK_CUR) == 7); // Size queries never move the cursor.
    CHECK(input->seek(input->opaque, (std::numeric_limits<std::int64_t>::min)(), SEEK_CUR) < 0);
    CHECK(input->seek(input->opaque, (std::numeric_limits<std::int64_t>::max)(), SEEK_END) < 0);
    CHECK(input->seek(input->opaque, 1, AVSEEK_SIZE | SEEK_CUR) < 0);
    CHECK(input->seek(input->opaque, 0, SEEK_CUR) == 7); // Rejected seeks also preserve position.
    CHECK(input->seek(input->opaque, -3, SEEK_END | AVSEEK_FORCE) == size - 3);
    Byte tail[3];
    CHECK(input->read_packet(input->opaque, tail, 3) == 3);
    CHECK(std::memcmp(tail, plain.data() + plain.size() - 3, 3) == 0);
    CHECK(input->read_packet(input->opaque, tail, 3) == AVERROR_EOF);
    CHECK(input->seek(input->opaque, 1, SEEK_END) < 0);
    auto other = create();
    CHECK(other->seek(other->opaque, 0, SEEK_CUR) == 0);
    CHECK(input->seek(input->opaque, 0, SEEK_CUR) == size);
    CHECK(input->seek(input->opaque, -size, SEEK_CUR) == 0);
}

void failure_contract(const KeyIv& key, const Bytes& wav) {
    auto source = std::make_shared<MemorySource>(transform_buffer(key, Mode::encrypt, wav.data(), wav.size()));
    auto create = ofe::avio::makeInput<DecryptReader>(source, key);
    auto input = create();

    auto preview = ofe::avio::Context{nullptr, nullptr};
    source->fail = true;
    CHECK(ofe::avio::open(create, preview) == AVERROR_EXTERNAL);
    CHECK(!preview);

    source->fail = false;
    CHECK(ofe::avio::open(create, preview) == 0);
    CHECK(preview->opaque != input->opaque);

    source->fail = true;
    Byte bytes[16]{};
    CHECK(input->read_packet(input->opaque, bytes, 16) == AVERROR(EIO)); // No exception crosses the AVIO callback.

    source->fail = false;
    CHECK(input->read_packet(input->opaque, bytes, 1) == 1);
    constexpr auto start = 65536 - 6;
    CHECK(input->seek(input->opaque, start, SEEK_SET) == start);

    source->fail = true;
    CHECK(input->read_packet(input->opaque, bytes, 16) == AVERROR(EIO));
    CHECK(input->seek(input->opaque, 0, SEEK_CUR) == start);

    source->fail = false;
    CHECK(input->read_packet(input->opaque, bytes, 16) == 16);
    CHECK(std::memcmp(bytes, wav.data() + start, 16) == 0);

    {
        auto invalid = std::make_shared<MemorySource>(transform_buffer(key, Mode::encrypt, bytes, 16));
        auto failed = Demuxer(ofe::avio::makeInput<DecryptReader>(invalid, key));
        CHECK(!failed.open()); // Unknown format fails during consumer-side probe.
        CHECK(failed.format == nullptr);
    }

    auto empty = ofe::avio::fromMemory(nullptr, 0)();
    auto byte = Byte{};
    CHECK(empty->seek(empty->opaque, 0, AVSEEK_SIZE) == 0);
    CHECK(empty->read_packet(empty->opaque, &byte, 1) == AVERROR_EOF);
    CHECK(empty->seek(empty->opaque, 1, SEEK_SET) < 0);
}

void retained_input(const Bytes& wav) {
    auto data = std::make_shared<Bytes>(wav);
    auto token = std::weak_ptr<Bytes>(data);
    auto source = std::make_shared<ofe::files::MemorySource>(data->data(), data->size(), data);
    auto create = ofe::avio::makeInput<ofe::files::Reader>(source);
    auto copy = create;
    data.reset();
    source.reset();
    create = {};

    auto first = copy();
    auto second = copy();
    copy = {};
    CHECK(first->seek(first->opaque, 9, SEEK_SET) == 9);
    first.reset();

    CHECK(!token.expired());
    CHECK(second->seek(second->opaque, 0, SEEK_CUR) == 0);
    second.reset();
    CHECK(token.expired());
}

int main() {
    try {
        const std::uint32_t samples = 8000 * 30;
        Bytes wav{'R','I','F','F'};
        word(wav, samples*2+36, 4); wav.insert(wav.end(), {'W','A','V','E','f','m','t',' '});
        word(wav, 16, 4); word(wav, 1, 2); word(wav, 1, 2); word(wav, 8000, 4);
        word(wav, 16000, 4); word(wav, 2, 2); word(wav, 16, 2); wav.insert(wav.end(), {'d','a','t','a'});
        word(wav, samples*2, 4);
        for (std::uint32_t i = 0; i < samples; ++i) word(wav, i % 100, 2);
        const auto key = keygen::from_utf16(u"abc");
        auto source = std::make_shared<MemorySource>(transform_buffer(key, Mode::encrypt, wav.data(), wav.size()));
        auto encrypted = ofe::avio::makeInput<DecryptReader>(source, key);
        CHECK(source->transferred == 0);
        seek_contract(encrypted, wav);
        CHECK(source->transferred < wav.size());
        demux(encrypted, wav, samples);

        auto padded = Bytes(37, 0xab);
        padded.insert(padded.end(), wav.begin(), wav.end());
        padded.resize(padded.size() + 50, 0xcd);
        auto memory = ofe::avio::fromMemory(padded.data() + 37, wav.size());
        seek_contract(memory, wav);
        demux(memory, wav, samples);

        auto direct = ofe::avio::makeInput<ofe::files::Reader>(std::make_shared<MemorySource>(wav));
        seek_contract(direct, wav);
        demux(direct, wav, samples);

        retained_input(wav);
        failure_contract(key, wav);
        std::cout << "PASS: streaming decryption, explicit probe, memory/encrypted WAV payload, seek, independent preview and IO failures\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n'; return 1;
    }
}
