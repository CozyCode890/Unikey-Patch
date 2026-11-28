// ukpatch.dll — loaded by the patched UniKeyNT.exe through an extra import
// (see patches/loader/add_import.py).
//
//  * Normal start: starts the agent thread (CLI server, per-app rules, tray
//    menu item) inside UniKey.
//  * "UniKeyNT.exe --get" etc.: redirects the exe entry point to the CLI so
//    UniKey's own startup (and its "already running" message) never runs.
#include <windows.h>

#include <cstdint>

#include "agent.h"
#include "cli.h"

extern "C" __declspec(dllexport) void UkPatchLoad() {}

namespace {

extern "C" void cliEntryThunk() { uk::cliEntry(); }

// Overwrite the exe entry point with: mov rax, imm64 / jmp rax
bool redirectEntryPoint(void* target) {
    auto* base = reinterpret_cast<unsigned char*>(GetModuleHandleW(nullptr));
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
    unsigned char* entry = base + nt->OptionalHeader.AddressOfEntryPoint;
    unsigned char stub[12] = {0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xE0};
    auto addr = reinterpret_cast<uint64_t>(target);
    for (int i = 0; i < 8; ++i) stub[2 + i] = static_cast<unsigned char>(addr >> (8 * i));
    DWORD old;
    if (!VirtualProtect(entry, sizeof(stub), PAGE_EXECUTE_READWRITE, &old)) return false;
    for (size_t i = 0; i < sizeof(stub); ++i) entry[i] = stub[i];
    VirtualProtect(entry, sizeof(stub), old, &old);
    FlushInstructionCache(GetCurrentProcess(), entry, sizeof(stub));
    return true;
}

}  // namespace

BOOL WINAPI DllMain(HINSTANCE dll, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(dll);
        if (uk::isCliCommandLine()) {
            redirectEntryPoint(reinterpret_cast<void*>(&cliEntryThunk));
        } else {
            uk::startAgent(dll);
        }
    }
    return TRUE;
}
