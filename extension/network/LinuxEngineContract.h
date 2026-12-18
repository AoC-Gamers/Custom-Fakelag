#pragma once
#include "LinuxPacketCode.h"
#include <IMemoryUtils.h>
#include <dlfcn.h>
#include <link.h>

namespace LinuxEngineContract {
struct Module {
    uintptr_t base;
    const Elf32_Phdr* segments;
    size_t count;

    size_t Available(const void* ptr, bool code) const {
        const uintptr_t address = reinterpret_cast<uintptr_t>(ptr);
        if (!address || address < base) return 0;
        const auto rva = address - base;
        for (size_t i = 0; i < count; ++i) {
            const auto& ph = segments[i];
            if (ph.p_type != PT_LOAD || !(ph.p_flags & PF_R) ||
                !(ph.p_flags & (code ? PF_X : PF_W)) || rva < ph.p_vaddr) continue;
            const auto offset = rva - ph.p_vaddr;
            if (offset < ph.p_memsz) return ph.p_memsz - offset;
        }
        return 0;
    }
};

inline int FindModule(dl_phdr_info* info, size_t, void* context)
{
    auto& module = *static_cast<Module*>(context);
    if (info->dlpi_addr != module.base) return 0;
    module.segments = info->dlpi_phdr;
    module.count = info->dlpi_phnum;
    return 1;
}

inline void* Identify(const void* lag, const double* time, const char*& error)
{
    error = "Linux: expected engine_srv.so with readable i386 code and writable clock";
    Dl_info owner{};
    if (!lag || !time || !dladdr(lag, &owner) || !owner.dli_fbase || !owner.dli_fname) return nullptr;
    const char* slash = std::strrchr(owner.dli_fname, '/');
    if (std::strcmp(slash ? slash + 1 : owner.dli_fname, "engine_srv.so")) return nullptr;
    Module module{reinterpret_cast<uintptr_t>(owner.dli_fbase), nullptr, 0};
    dl_iterate_phdr(FindModule, &module);
    if (!module.Available(lag, true) || module.Available(time, false) < sizeof(double)) return nullptr;

    error = "Linux: engine symbol resolver unavailable";
    IMemoryUtils* memory = nullptr;
    if (!SM_GET_LATE_IFACE(MEMORYUTILS, memory) || !memory) return nullptr;
    void* handle = dlopen(owner.dli_fname, RTLD_NOLOAD | RTLD_NOW);
    if (!handle) return nullptr;
    auto resolve = [&](const char* name) { return memory->ResolveSymbol(handle, name); };
    auto code = [&](const char* name) {
        auto* p = static_cast<const unsigned char*>(resolve(name));
        return PacketCode::Code{p, module.Available(p, true), reinterpret_cast<uintptr_t>(p)};
    };
    const auto hook = code("_Z13NET_LagPacketbP11netpacket_s");
    const auto get = code("_Z13NET_GetPacketiPh");
    const auto process = code("_Z17NET_ProcessSocketiP28IConnectionlessPacketHandler");
    const auto receive = code("_Z19NET_ReceiveDatagramiP11netpacket_s");
    const auto loop = code("_Z17NET_GetLoopPacketP11netpacket_s");
    const auto reader = code("_ZN8CBitRead12StartReadingEPKviii");
    auto* clock = resolve("net_time");
    auto* table = resolve("_ZL11net_packets");
    dlclose(handle);
    error = "Linux: unexpected NET_LagPacket, net_time or net_packets";
    if (hook.data != lag || time != clock || module.Available(table, false) < 20) return nullptr;
    const char* mismatch = PacketCode::CheckLinux(hook, get, process, receive, loop, reader,
        reinterpret_cast<uintptr_t>(table), reinterpret_cast<uintptr_t>(clock));
    if (mismatch) {
        error = mismatch;
        return nullptr;
    }
    error = "Linux x86 packet contract verified";
    return table;
}
} // namespace LinuxEngineContract
