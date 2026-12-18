// Isolated process: maps the exact PE without executing DllMain/imports.
// Tests the actual SDK representation and adapter, NOT a running SRCDS.
#include "../../extension/network/L4D2PacketAdapter.h"
#include "../../extension/network/WindowsEngineContract.h"
#include <iostream>
#include <array>
#include <cmath>
#include <limits>
namespace {
int failures = 0;
void Check(bool value, const char* name) {
    std::cout << (value ? "PASS " : "FAIL ") << name << '\n';
    if (!value) ++failures;
}
}
int wmain(int argc, wchar_t** argv)
{
    if (argc != 2) return 2;
    HMODULE module = LoadLibraryExW(argv[1], nullptr, DONT_RESOLVE_DLL_REFERENCES);
    if (!module) return 3;
    auto* base = reinterpret_cast<unsigned char*>(module);
    WindowsPacketImage::Image image;
    WindowsPacketImage::Bindings bindings;
    const char* error = nullptr;
    if (!WindowsEngineContract::LoadImage(module, image, bindings, error) || !bindings.fill) {
        std::cerr << (error ? error : "Missing FillServerInfo fixture") << '\n';
        return 3;
    }
    const void* lag = base + bindings.lag;
    auto* time = reinterpret_cast<double*>(base + bindings.clock);
    L4D2PacketAdapter adapter;
    Check(!adapter.Initialize(nullptr, time), "unresolved function refused");
    Check(!adapter.Initialize(base + bindings.lag + 1, time), "wrong RVA refused");
    double foreignTime = 12;
    Check(!adapter.Initialize(lag, &foreignTime), "foreign time refused");
    const bool identified = adapter.Initialize(lag, time); Check(identified, adapter.Diagnostic());
    if (!adapter.IsRuntimeValidated()) return 4;
    auto* dosHeader = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    auto* peHeader = reinterpret_cast<IMAGE_NT_HEADERS32*>(base + dosHeader->e_lfanew);
    DWORD headerProtection;
    VirtualProtect(peHeader, sizeof(*peHeader), PAGE_READWRITE, &headerProtection);
    const WORD previousMachine = peHeader->FileHeader.Machine;
    peHeader->FileHeader.Machine = IMAGE_FILE_MACHINE_AMD64;
    Check(!adapter.Initialize(lag, time), "incompatible loaded architecture header refused");
    peHeader->FileHeader.Machine = previousMachine;
    VirtualProtect(peHeader, sizeof(*peHeader), headerProtection, &headerProtection);
    Check(adapter.Initialize(lag, time), "restored exact headers accepted");
    const double previousTime = *time;
    *time = std::numeric_limits<double>::quiet_NaN();
    Check(!adapter.Initialize(lag, time) && !adapter.IsRuntimeValidated(), "nonfinite engine clock refused");
    *time = previousTime;
    Check(adapter.Initialize(lag, time), "finite clock restores eligibility");
    std::cout << "mapped_base=" << static_cast<void*>(base) << " lag=" << lag << " net_time=" << time
              << " packet_size=" << sizeof(netpacket_t) << " packet_alignment=" << alignof(netpacket_t)
              << " reader_size=" << sizeof(bf_read) << '\n';
    auto** table = reinterpret_cast<netpacket_t**>(base + bindings.table);
    auto* count = reinterpret_cast<int*>(base + bindings.table + 12);
    const int previousCount = *count; *count = 3;
    netpacket_t packets[3];
    auto* previousTable = *table; *table = packets;
    auto* buffer = static_cast<unsigned char*>(VirtualAlloc(nullptr, WindowsEngineContract::BufferBytes,
                                                           MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    if (!buffer) return 5;
    auto& packet = packets[1];
    packet.source = 1; packet.data = buffer; packet.received = 10;
    packet.size = 4; packet.wiresize = 8; packet.stream = false;
    const unsigned char opaqueStream = 0xa5;
    std::memcpy(&packet.stream, &opaqueStream, 1);
    std::memcpy(buffer, "test", 4);
    std::array<unsigned char, sizeof(bf_read)> reader;
    std::memcpy(reader.data(), &packet.message, reader.size());
    std::memset(&packet.message, 0xa5, sizeof(packet.message));
    EnginePacketView view;
    Check(adapter.Capture(packet, view), "capture ignores unprepared SDK reader");
    Check(adapter.DestinationCapacity(packet, true) == WindowsEngineContract::BufferBytes,
          "new data gets physical capacity");
    packet.size = 0;
    Check(adapter.DestinationCapacity(packet, false) == WindowsEngineContract::BufferBytes,
          "no new data still has full allocation");
    *count = 1;
    Check(!adapter.DestinationCapacity(packet, false), "packet outside constructed vector count rejected");
    *count = 3;
    netpacket_t foreign;
    foreign.source = 1; foreign.data = buffer;
    Check(!adapter.DestinationCapacity(foreign, false), "foreign packet rejected");
    QueuedPacket queued;
    queued.metadata = view; queued.metadata.data = nullptr;
    queued.payload.reset(new unsigned char[4]); std::memcpy(queued.payload.get(), "test", 4);
    *time = 42;
    std::array<unsigned char, sizeof(netpacket_t)> before;
    std::memcpy(before.data(), &packet, before.size());
    Check(!adapter.Restore(queued, packet, 3) && !std::memcmp(before.data(), &packet, before.size()),
          "insufficient capacity is transactional");
    Check(adapter.Restore(queued, packet, WindowsEngineContract::BufferBytes) &&
          packet.data == buffer && packet.received == 42 && packet.size == 4 &&
          packet.pNext == nullptr && !std::memcmp(buffer, "test", 4), "SDK restore preserves buffer and native timestamp");
    std::array<unsigned char, sizeof(bf_read)> poison; poison.fill(0xa5);
    Check(!std::memcmp(&packet.message, poison.data(), poison.size()), "restore never touches stale reader");
    Check(!std::memcmp(&packet.stream, &opaqueStream, 1), "unprepared stream byte is neither interpreted nor overwritten");
    packet.stream = false;
    std::memcpy(&packet.message, reader.data(), reader.size());
    packet.message.StartReading(packet.data, packet.size, 0, -1);
    Check(packet.message.GetBasePointer() == buffer && packet.message.GetNumBitsRead() == 0 &&
          packet.message.ReadUBitLong(8) == static_cast<unsigned char>('t'),
          "SDK caller operation rebuilds reader pointers and cursor");
    DWORD oldProtect;
    VirtualProtect(buffer, WindowsEngineContract::BufferBytes, PAGE_READONLY, &oldProtect);
    Check(!adapter.DestinationCapacity(packet, false), "non-writable allocation rejected");
    VirtualProtect(buffer, WindowsEngineContract::BufferBytes, oldProtect, &oldProtect);
    *table = previousTable;
    *count = previousCount;
    *time = previousTime;
    VirtualFree(buffer, 0, MEM_RELEASE);
    // Alter only this non-executing mapped image, never code in a live server.
    auto* code = base + bindings.lag;
    VirtualProtect(code, 1, PAGE_EXECUTE_READWRITE, &oldProtect);
    const unsigned char saved = *code; *code ^= 1;
    Check(!adapter.Initialize(lag, time) && !adapter.IsRuntimeValidated() && *code == (saved ^ 1),
          "modified loaded code refused without writes");
    *code = saved; VirtualProtect(code, 1, oldProtect, &oldProtect);
    Check(adapter.Initialize(lag, time), "identity retry after isolated patch restored");
    // Simulate the exact independently observed Left4DHooks entry patch in
    // this non-executing image. Do not execute either the DLL or this callback.
    auto* fillEntry = base + bindings.fill;
    std::array<unsigned char, WindowsEngineCode::EntryDetourBytes> fillOriginal;
    std::memcpy(fillOriginal.data(), fillEntry, fillOriginal.size());
    auto* callback = static_cast<unsigned char*>(VirtualAlloc(nullptr, 64,
        MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    Check(callback != nullptr, "allocate isolated executable detour target");
    if (callback) {
        std::memset(callback, 0xcc, 64);
        VirtualProtect(fillEntry, fillOriginal.size(), PAGE_EXECUTE_READWRITE, &oldProtect);
        fillEntry[0] = 0xe9;
        const uint32_t displacement = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(callback)) -
            static_cast<uint32_t>(reinterpret_cast<uintptr_t>(fillEntry) + 5);
        std::memcpy(fillEntry + 1, &displacement, sizeof(displacement));
        std::array<unsigned char, WindowsEngineCode::EntryDetourBytes> installedJump;
        std::memcpy(installedJump.data(), fillEntry, installedJump.size());
        Check(adapter.Initialize(lag, time) && adapter.IsRuntimeValidated() &&
              !std::memcmp(installedJump.data(), fillEntry, installedJump.size()),
              "existing Left4DHooks-shaped detour permits initialization without modifying it");
        Check(adapter.Initialize(lag, time), "reload accepts the same active entry detour");
        DWORD callbackProtect;
        VirtualProtect(callback, 64, PAGE_READWRITE, &callbackProtect);
        Check(!adapter.Initialize(lag, time), "non-executable callback refused");
        VirtualProtect(callback, 64, callbackProtect, &callbackProtect);
        for (DWORD protection : {DWORD(PAGE_NOACCESS), DWORD(PAGE_EXECUTE)}) {
            DWORD previous;
            VirtualProtect(callback, 64, protection, &previous);
            Check(!adapter.Initialize(lag, time), "unreadable or inaccessible callback refused");
            VirtualProtect(callback, 64, previous, &previous);
        }
        for (uintptr_t target : {uintptr_t(0), reinterpret_cast<uintptr_t>(fillEntry),
                                 reinterpret_cast<uintptr_t>(code), uintptr_t(1)}) {
            const uint32_t relative = static_cast<uint32_t>(target) -
                static_cast<uint32_t>(reinterpret_cast<uintptr_t>(fillEntry) + 5);
            std::memcpy(fillEntry + 1, &relative, sizeof(relative));
            Check(!adapter.Initialize(lag, time), "null loop internal or invalid callback refused");
        }
        std::memcpy(fillEntry, installedJump.data(), installedJump.size());
        for (uintptr_t rva : {uintptr_t(bindings.fill - 1),
                              uintptr_t(bindings.fill + 5),
                              uintptr_t(bindings.lag + 0x1cc), uintptr_t(bindings.receive), uintptr_t(bindings.reader)}) {
            auto* byte = base + rva;
            DWORD protection;
            VirtualProtect(byte, 1, PAGE_EXECUTE_READWRITE, &protection);
            const unsigned char original = *byte; *byte ^= 1;
            Check(!adapter.Initialize(lag, time) && *byte == (original ^ 1) &&
                  !std::memcmp(fillEntry, installedJump.data(), installedJump.size()),
                  "adjacent packet reader or clock change refused without writes");
            *byte = original;
            VirtualProtect(byte, 1, protection, &protection);
        }
        DWORD hookProtect;
        VirtualProtect(code, 1, PAGE_EXECUTE_READWRITE, &hookProtect);
        *code ^= 1;
        Check(!adapter.Initialize(lag, time), "packet hook modification refused even with compatible detour");
        *code = saved;
        VirtualProtect(code, 1, hookProtect, &hookProtect);
        fillEntry[0] = 0x90;
        Check(!adapter.Initialize(lag, time), "arbitrary FillServerInfo patch refused");
        std::memcpy(fillEntry, fillOriginal.data(), fillOriginal.size());
        VirtualProtect(fillEntry, fillOriginal.size(), oldProtect, &oldProtect);
        VirtualFree(callback, 0, MEM_RELEASE);
        Check(adapter.Initialize(lag, time), "identity accepts original image after isolated compatibility test");
    }
    FreeLibrary(module);
    return failures ? 1 : 0;
}
