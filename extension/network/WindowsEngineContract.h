#pragma once
// Verify the packet contract before using addresses supplied by gamedata.
#if defined(_WIN32) && !defined(UNIT_TEST)
#include <windows.h>
#include <cwchar>
#include "WindowsPacketImage.h"
#include <vector>
#include <cstring>
#include <cstdint>
#include "WindowsCodeCompatibility.h"

namespace WindowsEngineContract {
constexpr size_t BufferBytes = PacketCode::Capacity;

inline bool Region(const void* address, size_t bytes, bool write = false, bool execute = false, const void* owner = nullptr)
{
    uintptr_t cursor = reinterpret_cast<uintptr_t>(address);
    if (!cursor || !bytes || bytes > UINTPTR_MAX - cursor) return false;
    const uintptr_t end = cursor + bytes;
    while (cursor < end) {
        MEMORY_BASIC_INFORMATION region{};
        if (!VirtualQuery(reinterpret_cast<void*>(cursor), &region, sizeof(region)) ||
            (owner && region.AllocationBase != owner) || region.State != MEM_COMMIT || (region.Protect & (PAGE_GUARD | PAGE_NOACCESS))) return false;
        const DWORD p = region.Protect & 0xff;
        const bool readable = p == PAGE_READONLY || p == PAGE_READWRITE || p == PAGE_WRITECOPY ||
            p == PAGE_EXECUTE_READ || p == PAGE_EXECUTE_READWRITE || p == PAGE_EXECUTE_WRITECOPY;
        const bool writable = p == PAGE_READWRITE || p == PAGE_WRITECOPY ||
            p == PAGE_EXECUTE_READWRITE || p == PAGE_EXECUTE_WRITECOPY;
        const bool executable = p == PAGE_EXECUTE_READ || p == PAGE_EXECUTE_READWRITE || p == PAGE_EXECUTE_WRITECOPY;
        if (!readable || (write && !writable) || (execute && !executable)) return false;
        const uintptr_t next = reinterpret_cast<uintptr_t>(region.BaseAddress) + region.RegionSize;
        if (next <= cursor) return false;
        cursor = next;
    }
    return true;
}

inline bool ReadModuleFile(HMODULE module, std::vector<unsigned char>& file)
{
    wchar_t path[32768];
    const DWORD length = GetModuleFileNameW(module, path, 32768);
    if (!length || length >= 32768) return false;
    const wchar_t* name = std::wcsrchr(path, L'\\');
    if (_wcsicmp(name ? name + 1 : path, L"engine.dll")) return false;
    HANDLE handle = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    bool ok = GetFileSizeEx(handle, &size) && size.QuadPart > 0 && size.QuadPart <= 16 * 1024 * 1024;
    if (ok) {
        file.resize(static_cast<size_t>(size.QuadPart));
        DWORD read = 0;
        ok = ReadFile(handle, file.data(), static_cast<DWORD>(file.size()), &read, nullptr) && read == file.size();
    }
    CloseHandle(handle);
    return ok;
}

inline bool LoadImage(HMODULE owner, WindowsPacketImage::Image& image,
                      WindowsPacketImage::Bindings& bindings, const char*& error)
{
    error = "Windows: engine.dll file or PE32 sections/relocations invalid";
    WindowsPacketImage::Bytes file;
    if (!ReadModuleFile(owner, file) || !image.Map(file, reinterpret_cast<uintptr_t>(owner))) return false;
    error = WindowsPacketImage::Inspect(image, bindings);
    return !error;
}

inline void* Identify(const void* lag, const double* time, const char*& error)
{
    error = "Windows: unresolved or foreign module addresses";
    HMODULE owner = nullptr, timeOwner = nullptr;
    const DWORD flags = GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT;
    if (!lag || !time || !GetModuleHandleExW(flags, reinterpret_cast<LPCWSTR>(lag), &owner) ||
        !GetModuleHandleExW(flags, reinterpret_cast<LPCWSTR>(time), &timeOwner) || owner != timeOwner) return nullptr;

    WindowsPacketImage::Image image;
    WindowsPacketImage::Bindings bindings;
    if (!LoadImage(owner, image, bindings, error)) return nullptr;
    const auto* base = reinterpret_cast<const unsigned char*>(owner);
    auto* table = reinterpret_cast<unsigned char*>(owner) + bindings.table;
    error = "Windows: packet addresses, loaded headers or memory permissions mismatch";
    if (lag != base + bindings.lag || reinterpret_cast<const void*>(time) != base + bindings.clock ||
        !Region(base, image.headers, false, false, owner) || std::memcmp(base, image.data.data(), image.headers) ||
        !Region(time, sizeof(double), true, false, owner) || !Region(table, 20, true, false, owner) ||
        !Region(base + image.text, image.textSize, false, true, owner)) return nullptr;

    error = "Windows: loaded executable bytes differ from relocated engine.dll";
    bool compatibleFillDetour = false;
    if (!WindowsEngineCode::MatchesExecutableRange(base, image.data.data(), image.data.size(),
        image.base, image.text, image.textSize, bindings.fill, [&](uint32_t target) {
            compatibleFillDetour = Region(reinterpret_cast<const void*>(static_cast<uintptr_t>(target)),
                                           WindowsEngineCode::EntryDetourBytes, false, true);
            return compatibleFillDetour;
        })) return nullptr;
    error = compatibleFillDetour
        ? "Windows x86 packet contract verified with compatible FillServerInfo entry detour"
        : "Windows x86 packet contract verified";
    return table;
}
} // namespace WindowsEngineContract
#endif
