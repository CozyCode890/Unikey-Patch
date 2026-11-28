#include "unikey.h"

#include <cstdint>
#include <cstring>

namespace uk {
namespace {

constexpr wchar_t kMainWindowClass[] = L"UniKey MainWnd";
constexpr WPARAM kTrayIconId = 0x1abf;
constexpr size_t kOffMainWnd = 0x850;
constexpr size_t kOffIconMsg = 0x858;

// -1 = wildcard byte
constexpr int kSignature[] = {
    0x48, 0x8B, 0x15, -1,   -1,   -1,   -1,
    0xC7, 0x44, 0x24, 0x20, 0x04, 0x00, 0x00, 0x00,
    0x48, 0x8B, 0x82, 0x50, 0x08, 0x00, 0x00,
};
constexpr size_t kSignatureLen = sizeof(kSignature) / sizeof(kSignature[0]);

bool matchAt(const unsigned char* p) {
    for (size_t i = 0; i < kSignatureLen; ++i)
        if (kSignature[i] >= 0 && p[i] != static_cast<unsigned char>(kSignature[i])) return false;
    return true;
}

bool readable(const void* p, size_t n) {
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery(p, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return false;
    if (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) return false;
    auto end = static_cast<const unsigned char*>(mbi.BaseAddress) + mbi.RegionSize;
    return static_cast<const unsigned char*>(p) + n <= end;
}

}  // namespace

HWND findOwnMainWindow() {
    const DWORD self = GetCurrentProcessId();
    HWND w = nullptr;
    while ((w = FindWindowExW(nullptr, w, kMainWindowClass, nullptr)) != nullptr) {
        DWORD pid = 0;
        GetWindowThreadProcessId(w, &pid);
        if (pid == self) return w;
    }
    return nullptr;
}

bool UniKey::attach(HWND mainWnd) {
    block_ = nullptr;
    wnd_ = mainWnd;
    auto* base = reinterpret_cast<unsigned char*>(GetModuleHandleW(nullptr));
    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    auto* sec = IMAGE_FIRST_SECTION(nt);
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        if (!(sec[i].Characteristics & IMAGE_SCN_MEM_EXECUTE)) continue;
        unsigned char* code = base + sec[i].VirtualAddress;
        const size_t size = sec[i].Misc.VirtualSize;
        for (size_t off = 0; off + kSignatureLen <= size; ++off) {
            if (code[off] != 0x48 || !matchAt(code + off)) continue;
            int32_t disp;
            std::memcpy(&disp, code + off + 3, sizeof(disp));
            auto** global = reinterpret_cast<unsigned char**>(code + off + 7 + disp);
            if (!readable(global, sizeof(*global))) continue;
            unsigned char* block = *global;
            if (!block || !readable(block, kOffIconMsg + 4)) continue;
            HWND w;
            UINT msg;
            std::memcpy(&w, block + kOffMainWnd, sizeof(w));
            std::memcpy(&msg, block + kOffIconMsg, sizeof(msg));
            if (w != mainWnd || msg < WM_USER || msg > 0xBFFF) continue;
            block_ = block;
            iconMsg_ = msg;
            return true;
        }
    }
    return false;
}

int UniKey::state() const {
    if (!attached()) return -1;
    return *reinterpret_cast<volatile int*>(block_) ? 1 : 0;
}

int UniKey::toggle() {
    if (!attached()) return -1;
    DWORD_PTR res = 0;
    if (!SendMessageTimeoutW(wnd_, iconMsg_, kTrayIconId, WM_LBUTTONDOWN, SMTO_ABORTIFHUNG | SMTO_BLOCK, 2000, &res))
        return -1;
    return state();
}

int UniKey::set(int vietnamese) {
    int cur = state();
    if (cur < 0) return -1;
    return cur == (vietnamese ? 1 : 0) ? cur : toggle();
}

}  // namespace uk
