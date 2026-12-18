#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

// Bounded views of i386 instructions. Logical addresses also allow offline
// checks against a module image without loading or executing the module.
namespace PacketCode {
constexpr uint32_t Capacity = 0x37ab0;
struct Code {
    const unsigned char* data;
    size_t size;
    uint32_t address;

    bool Contains(size_t offset, size_t length) const {
        return data && offset <= size && length <= size - offset;
    }
    template<size_t N>
    bool At(size_t offset, const char (&bytes)[N]) const {
        return Contains(offset, N - 1) && !std::memcmp(data + offset, bytes, N - 1);
    }
    bool Word(size_t offset, uint32_t expected) const {
        return Contains(offset, 4) && !std::memcmp(data + offset, &expected, 4);
    }
    bool Calls(uint32_t offset, uint32_t target) const {
        return At(offset, "\xe8") && Word(offset + 1, target - (address + offset + 5));
    }
};
} // namespace PacketCode
