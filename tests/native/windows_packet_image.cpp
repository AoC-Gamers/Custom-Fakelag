#include "../../extension/network/WindowsPacketImage.h"
#include "../../extension/network/WindowsCodeCompatibility.h"
#include <fstream>
#include <iostream>
#include <iterator>
#include <cassert>
using namespace WindowsPacketImage;

int main(int argc, char** argv)
{
    if (argc != 2) return 2;
    std::ifstream file(argv[1], std::ios::binary);
    Bytes bytes(std::istreambuf_iterator<char>(file), {});
    Image image;
    Bindings bindings;
    for (uint32_t base : {0u, 0x41000000u}) {
        if (!image.Map(bytes, base)) {
            std::cerr << "invalid PE32 layout or relocations\n";
            return 1;
        }
        if (const auto* error = Inspect(image, bindings)) {
            std::cerr << error << '\n';
            return 1;
        }
        std::cout << std::hex << "base=" << image.base << " lag=" << bindings.lag
                  << " table=" << bindings.table << " time=" << bindings.clock
                  << " get=" << bindings.get << " reader=" << bindings.reader
                  << " fill=" << bindings.fill << '\n';
        auto loaded = image.data;
        auto matches = [&] {
            return WindowsEngineCode::MatchesExecutableRange(loaded.data(), image.data.data(),
                image.data.size(), image.base, image.text, image.textSize, bindings.fill,
                [](uint32_t target) { return target == 0x02000000; });
        };
        assert(matches());
        if (bindings.fill) {
            const uint32_t distance = 0x02000000u - (image.base + bindings.fill + 5);
            loaded[bindings.fill] = 0xe9;
            std::memcpy(loaded.data() + bindings.fill + 1, &distance, 4);
            assert(matches());
        }
        loaded[bindings.get] ^= 1;
        assert(!matches());
        for (const auto rva : {bindings.lag, bindings.lag + 0x1cc, bindings.get + 0x12,
                bindings.get + 0x7e, bindings.get + 0xad, bindings.get + 0x35, bindings.reader,
                bindings.receive + 0x5d, bindings.allocation + 5, bindings.allocation + 0x22}) {
            image.data[rva] ^= 1;
            Bindings changed;
            assert(Inspect(image, changed));
            image.data[rva] ^= 1;
        }
    }
    const auto pe = Read(bytes, 60);
    bytes[pe + 8] ^= 1;
    assert(image.Map(bytes, 0) && !Inspect(image, bindings));
    for (const auto offset : {60u, pe + 4, pe + 6, pe + 80, pe + 160, pe + 164, pe + 248 + 20}) {
        Bytes broken = bytes;
        std::memset(broken.data() + offset, 0xff, 4);
        assert(!image.Map(broken, 0));
    }
    bytes.resize(64);
    assert(!image.Map(bytes, 0));
    std::cout << "PE32: rebasing, timestamp, packet mutations and malformed headers passed\n";
}
