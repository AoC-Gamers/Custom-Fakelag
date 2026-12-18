#pragma once
#include "PacketCode.h"
#include <vector>

namespace WindowsPacketImage {
using Bytes = std::vector<unsigned char>;
inline bool Fits(size_t limit, size_t offset, size_t count) {
    return offset <= limit && count <= limit - offset;
}

// Only read fields within a previously checked header, section or block.
template<typename T = uint32_t>
inline T Read(const Bytes& data, size_t offset) {
    T value;
    std::memcpy(&value, data.data() + offset, sizeof(value));
    return value;
}

struct Section {
    uint32_t rva, size, flags;
    bool Contains(uint32_t address, size_t bytes) const {
        return address >= rva && Fits(size, address - rva, bytes);
    }
};

struct Image {
    Bytes data;
    std::vector<Section> sections;
    uint32_t base = 0, headers = 0, text = 0, textSize = 0;

    bool Writable(uint32_t rva, size_t bytes) const {
        for (const auto& section : sections)
            if ((section.flags & 0xe0000000u) == 0xc0000000u && section.Contains(rva, bytes)) return true;
        return false;
    }

    bool Relocate(uint32_t start, uint32_t length, uint32_t delta) {
        if (!length || start < headers || !Fits(data.size(), start, length)) return false;
        const size_t end = start + length;
        for (size_t pos = start; pos < end;) {
            if (!Fits(end, pos, 8)) return false;
            const uint32_t page = Read(data, pos), size = Read(data, pos + 4);
            if (size < 8 || (size & 1) || size > end - pos || page >= data.size() || (page & 4095)) return false;
            for (size_t i = pos + 8; i < pos + size; i += 2) {
                const auto entry = Read<uint16_t>(data, i);
                if (!(entry >> 12)) continue;
                const uint32_t rva = page + (entry & 4095);
                if ((entry >> 12) != 3 || rva < headers || !Fits(data.size(), rva, 4) ||
                    (rva < end && rva + 4 > start)) return false;
                const uint32_t value = Read(data, rva) + delta;
                std::memcpy(data.data() + rva, &value, 4);
            }
            pos += size;
        }
        return true;
    }

    // PE32 only. Reject overlapping sections, truncated raw data and invalid
    // relocations before comparing any loaded code with its on-disk image.
    bool Map(const Bytes& file, uint32_t loadBase) {
        *this = Image{};
        if (file.size() < 64 || Read<uint16_t>(file, 0) != 0x5a4d) return false;
        const auto pe = Read(file, 60);
        if (pe < 64 || !Fits(file.size(), pe, 248) || Read(file, pe) != 0x4550 ||
            Read<uint16_t>(file, pe + 4) != 0x14c || Read<uint16_t>(file, pe + 20) != 224 ||
            Read<uint16_t>(file, pe + 24) != 0x10b || Read(file, pe + 116) < 6) return false;
        const auto count = Read<uint16_t>(file, pe + 6);
        const auto preferred = Read(file, pe + 52);
        const auto bytes = Read(file, pe + 80);
        headers = Read(file, pe + 84);
        base = loadBase ? loadBase : preferred;
        if (!base || !count || count > 96 || !Fits(headers, pe + 248, count * 40) ||
            headers > file.size() || headers > bytes || bytes > 64u * 1024 * 1024 ||
            bytes > UINT32_MAX - base) return false;
        data.resize(bytes);
        std::memcpy(data.data(), file.data(), headers);
        std::memcpy(data.data() + pe + 52, &base, 4);
        size_t previousEnd = headers;
        for (size_t i = 0; i < count; ++i) {
            const size_t entry = pe + 248 + i * 40;
            const Section s{Read(file, entry + 12), Read(file, entry + 8), Read(file, entry + 36)};
            const auto raw = Read(file, entry + 20), length = Read(file, entry + 16);
            if (s.rva < previousEnd || !s.size || !Fits(bytes, s.rva, s.size) ||
                !Fits(bytes, s.rva, length) || (length && raw < headers) ||
                !Fits(file.size(), raw, length)) return false;
            previousEnd = s.rva + (s.size > length ? s.size : length);
            if (length) std::memcpy(data.data() + s.rva, file.data() + raw, length);
            sections.push_back(s);
            if (s.flags & 0x20000000u) {
                if (text || !(s.flags & 0x40000000u) || length < s.size) return false;
                text = s.rva;
                textSize = s.size;
            }
        }
        return text && Relocate(Read(file, pe + 160), Read(file, pe + 164), base - preferred);
    }

    template<size_t N>
    uint32_t Unique(const char (&pattern)[N]) const {
        uint32_t found = 0;
        const auto* code = data.data() + text;
        for (uint32_t i = 0; i + N - 1 <= textSize; ++i) {
            if (code[i] != static_cast<unsigned char>(pattern[0]) || std::memcmp(code+i, pattern, N-1)) continue;
            if (found) return 0;
            found = text + i;
        }
        return found;
    }
    PacketCode::Code Function(uint32_t rva) const {
        if (rva < text || rva - text >= textSize) return {};
        return {data.data() + rva, textSize - (rva - text), rva};
    }
    uint32_t Target(uint32_t call) const {
        if (!Function(call).Contains(0, 5) || data[call] != 0xe8) return 0;
        return call + 5 + Read(data, call + 1);
    }
};

struct Bindings {
    uint32_t lag = 0, clock = 0, table = 0, fill = 0, get = 0, receive = 0, reader = 0, allocation = 0;
};

inline const char* Inspect(const Image& image, Bindings& out)
{
    out = {};
    out.lag = image.Unique("\x55\x8b\xec\x51\x57\x8b\x7d\x0c\x8b\x4f\x0c");
    out.get = image.Unique("\x55\x8b\xec\x53\x56\x57\x8b\x7d\x08\x8d\x34\xbf\xc1\xe6\x04\x03\x35");
    out.fill = image.Unique("\x55\x8b\xec\x53\x56\x57\x68\x04\x01\0\0");
    const auto lag = image.Function(out.lag), get = image.Function(out.get);
    if (!lag.At(11, "\x83\xf9\x03\x7c\x08\x8a\x45\x08") ||
        !lag.At(0x1ca, "\xdd\x05") || !lag.At(0x1d0, "\xdd\x5f\x10\x8b\x4e\x40\x89\x4f\x40\x8b\x56\x44\x89\x57\x44") ||
        !get.At(0x33, "\xdd\x05") ||
        !get.At(0x39, "\x8b\x45\x0c\xdd\x5e\x10\x89\x46\x18\x33\xc0\x56\x89\x7e\x0c\x89\x46\x40\x89\x46\x44\x89\x46\x4c\xc7\x46\x1c"))
        return "Windows: packet entry or field layout mismatch";
    const uint32_t time = Read(image.data, out.lag + 0x1cc);
    out.clock = time - image.base;
    out.table = Read(image.data, out.get + 0x11) - image.base;
    if (!get.Word(0x35, time) || out.clock % 8 || out.table % 4 ||
        !image.Writable(out.clock, 8) || !image.Writable(out.table, 20) ||
        (out.clock < out.table + 20 && out.table < out.clock + 8))
        return "Windows: invalid net_time or net_packets";
    // The vector initializer must grow the same table to three socket entries.
    const auto init = image.Unique("\x83\xf8\x03\x7d\x15\x6a\0\xba\x03\0\0\0\x2b\xd0\x52\x50\xb9");
    const auto vector = image.Function(init - 5);
    if (!vector.At(0, "\xa1") || !vector.Word(1, image.base + out.table + 12) ||
        !vector.Word(22, image.base + out.table) || !vector.At(26, "\xe8"))
        return "Windows: NET_GetPacket disagrees with the packet vector initializer";
    const auto loop = image.Function(image.Target(out.get + 0x58));
    out.receive = image.Target(out.get + 0x6e);
    const auto receive = image.Function(out.receive);
    if (!loop.Calls(0x4b, out.lag) || !loop.Calls(0xac, out.lag) ||
        !receive.Calls(0x5a6, out.lag) || !receive.At(0x5c, "\x68") ||
        !receive.Word(0x5d, PacketCode::Capacity) || !receive.At(0x502, "\x68") ||
        !receive.Word(0x503, PacketCode::Capacity)) return "Windows: packet receive contract mismatch";
    out.reader = image.Target(out.get + 0xbc);
    if (!get.At(0x5d, "\x83\xc4\x04\x84\xc0\x75\x49") ||
        !get.At(0x73, "\x83\xc4\x08\x84\xc0\x75\x33\x56\x6a\0") || !get.Calls(0x7d, out.lag) ||
        !get.At(0x82, "\x83\xc4\x08\x84\xc0\x75\x24") ||
        !get.At(0xad, "\x8b\x4e\x40\x8b\x56\x18\x6a\xff\x6a\0\x51\x52\x8d\x4e\x1c") ||
        !image.Function(out.reader).At(0, "\x55\x8b\xec\x8b\x45\x08\x8b\x55\x0c\x56\x8b\x75\x14\x89\x41\x20\x89\x41\x18\x89\x51\x0c"))
        return "Windows: CBitRead reconstruction mismatch";
    // NET_ProcessSocket passes the same full buffer on the first and subsequent calls.
    out.allocation = image.Unique("\x3b\xf3\x75\xce\x68\xb8\x7a\x03\0\xe8");
    const auto pool = image.Function(out.allocation);
    if (!pool.Word(5, PacketCode::Capacity + 8) ||
        !pool.At(0x14, "\x83\xc4\x04\x83\xc0\x04\x89\x45\xfc\x3b\xc3\x75\x10\x68") ||
        !pool.Word(0x22, PacketCode::Capacity) ||
        !pool.At(0x2b, "\x83\xc4\x04\x89\x45\xfc\x8b\x4d\xfc\x8b\x55\x08\x51\x52") ||
        !pool.Calls(0x39, out.get) || !pool.At(0x296, "\x8b\x4d\xfc\x8b\x55\x08\x51\x52") ||
        !pool.Calls(0x29e, out.get)) return "Windows: packet buffer allocation mismatch";
    return nullptr;
}
} // namespace WindowsPacketImage
