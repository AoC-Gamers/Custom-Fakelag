// Offline only. The caller supplies bounded file slices and ELF virtual addresses.
#include "../../extension/network/LinuxPacketCode.h"
extern "C" const char* ValidatePackets(const PacketCode::Code* functions, uint32_t table, uint32_t clock)
{
    return PacketCode::CheckLinux(functions[0], functions[1], functions[2], functions[3],
                                  functions[4], functions[5], table, clock);
}
