#pragma once
#include "PacketCode.h"

namespace PacketCode {
// Offsets are relative to resolved function entries, never to the module.
// Both observed Linux layouts use cdecl and an 80-byte table stride.
inline const char* CheckLinux(Code lag, Code get, Code process, Code receive, Code loop,
                              Code reader, uint32_t table, uint32_t clock)
{
    if (!clock || !table || table % 4 || clock % 4 || (table >= clock ? table-clock < 8 : clock-table < 20))
        return "invalid net_packets or net_time";
    if (!lag.At(0, "\x55\x89\xe5\x56\x53\x83\xec\x20\x8b\x5d\x0c\x8b\x4d\x08\x8b\x53\x0c") ||
        !lag.At(0x228, "\xf2\x0f\x10\x05") || !lag.Word(0x22c, clock) ||
        !lag.At(0x230, "\xf2\x0f\x11\x43\x10"))
        return "NET_LagPacket arguments or clock mismatch";

    if (!get.At(0, "\x55\x89\xe5\x56\x53\x83\xec\x20\x8b\x75\x08\x8d\x1c\xb6\xc1\xe3\x04\x03\x1d") ||
        !get.Word(0x13, table) || !get.At(0x3c, "\x8b\x45\x0c\x89\x73\x0c\xf2\x0f\x10\x05") ||
        !get.Word(0x46, clock) ||
        !get.At(0x4a, "\xc7\x43\x40\0\0\0\0\xc7\x43\x44\0\0\0\0\xf2\x0f\x11\x43\x10\x89\x43\x18\xc7\x43\x4c\0\0\0\0\xc7\x43\x1c"))
        return "NET_GetPacket table or field layout mismatch";

    // Verify the full pool allocation, payload displacement, fallback and receive limit.
    if (!process.At(0x10a, "\xc7\x04\x24") || !process.Word(0x10d, Capacity + 8) ||
        !process.At(0x111, "\xe8") || !process.At(0x116, "\x89\xc3\x89\xde\x83\xc6\x08") ||
        !process.At(0x38c, "\xc7\x04\x24") || !process.Word(0x38f, Capacity) ||
        !process.At(0x393, "\xe8") || !process.At(0x398, "\x89\xc6\xe9\x90\xfd\xff\xff") ||
        !process.At(0x12f, "\x8b\x45\x08\x89\x74\x24\x04\x89\x04\x24") ||
        !process.Calls(0x139, get.address) ||
        !receive.At(0x70, "\xc7\x44\x24\x0c") || !receive.Word(0x74, Capacity) ||
        !receive.At(0x4ab, "\xc7\x44\x24\x08") || !receive.Word(0x4af, Capacity))
        return "NET_ProcessSocket or NET_ReceiveDatagram buffer mismatch";

    if (!get.Calls(0x71, loop.address) || !get.Calls(0xa7, receive.address) ||
        !get.Calls(0x10b, lag.address) || !receive.Calls(0x213, lag.address) ||
        !loop.Calls(0x163, lag.address) || !loop.Calls(0x1b5, lag.address))
        return "packet call targets differ";

    // Both fresh and queued packets must reach StartReading(data, size, 0, -1).
    if (!get.At(0x76, "\x84\xc0\x75\x36") || !get.At(0xac, "\x84\xc0\x74\x50") ||
        !get.At(0x100, "\x89\x5c\x24\x04\xc7\x04\x24\0\0\0\0") ||
        !get.At(0x110, "\x84\xc0\x75\x9c") ||
        !get.At(0xb0, "\xc7\x44\x24\x10\xff\xff\xff\xff\xc7\x44\x24\x0c\0\0\0\0"
                      "\x8b\x43\x40\x89\x44\x24\x08\x8b\x43\x18\x89\x44\x24\x04\x8d\x43\x1c\x89\x04\x24") ||
        !get.Calls(0xd4, reader.address) ||
        !reader.At(0, "\x55\x89\xe5\x56\x53\x8b\x5d\x18\x8b\x45\x08\x8b\x55\x0c\x8b\x4d\x10\x83\xfb\xff"))
        return "CBitRead reconstruction mismatch";
    return nullptr;
}
} // namespace PacketCode
