#include "ukbridge.h"

#include <tlhelp32.h>

#include <cstdint>
#include <cstring>
#include <cwctype>
#include <vector>

namespace uk {
namespace {

constexpr wchar_t kMainWindowClass[] = L"UniKey MainWnd";
constexpr WPARAM kTrayIconId = 0x1abf;
constexpr size_t kOffVietKey = 0x000;
constexpr size_t kOffMainWnd = 0x850;
constexpr size_t kOffIconMsg = 0x858;
constexpr size_t kBlockProbe = 0x860;

// mov rdx,[rip+disp32] / mov dword [rsp+20h],4 / mov rax,[rdx+850h]
// -1 = wildcard byte.
constexpr int kSignature[] = {
    0x48, 0x8B, 0x15, -1,   -1,   -1,   -1,
    0xC7, 0x44, 0x24, 0x20, 0x04, 0x00, 0x00, 0x00,
    0x48, 0x8B, 0x82, 0x50, 0x08, 0x00, 0x00,
};
constexpr size_t kSignatureLen = sizeof(kSignature) / sizeof(kSignature[0]);

bool matchAt(const unsigned char* p) {
    for (size_t i = 0; i < kSignatureLen; ++i) {
        if (kSignature[i] >= 0 && p[i] != static_cast<unsigned char>(kSignature[i])) return false;
    }
    return true;
}

std::wstring lastErrorText(const wchar_t* what) {
    wchar_t buf[64];
    swprintf(buf, 64, L" (Win32 error %lu)", GetLastError());
    return std::wstring(what) + buf;
}

}  // namespace

Bridge::~Bridge() { disconnect(); }

void Bridge::disconnect() {
    if (proc_) CloseHandle(proc_);
    proc_ = nullptr;
    hwnd_ = nullptr;
    pid_ = 0;
    block_ = 0;
    iconMsg_ = 0;
    exePath_.clear();
}

bool Bridge::fail(const std::wstring& msg) {
    error_ = msg;
    disconnect();
    return false;
}

bool Bridge::readRemote(uintptr_t addr, void* buf, size_t size) {
    SIZE_T got = 0;
    return ReadProcessMemory(proc_, reinterpret_cast<LPCVOID>(addr), buf, size, &got) && got == size;
}

bool Bridge::alive() const {
    return proc_ && block_ && IsWindow(hwnd_) && WaitForSingleObject(proc_, 0) == WAIT_TIMEOUT;
}

bool Bridge::ensure() { return alive() || connect(); }

bool Bridge::connect() {
    disconnect();
    error_.clear();

    hwnd_ = FindWindowW(kMainWindowClass, nullptr);
    if (!hwnd_) return fail(L"UniKey is not running (window \"UniKey MainWnd\" not found)");
    GetWindowThreadProcessId(hwnd_, &pid_);
    if (!pid_) return fail(L"cannot get UniKey process id");

    proc_ = OpenProcess(PROCESS_VM_READ | PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid_);
    if (!proc_) {
        return fail(lastErrorText(L"cannot open UniKey process — if UniKey runs as administrator, run this tool as administrator too"));
    }

    // Main module = first entry of the module snapshot.
    HANDLE snap = INVALID_HANDLE_VALUE;
    for (int i = 0; i < 5 && snap == INVALID_HANDLE_VALUE; ++i) {
        snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, pid_);
        if (snap == INVALID_HANDLE_VALUE && GetLastError() != ERROR_BAD_LENGTH) break;
    }
    if (snap == INVALID_HANDLE_VALUE) {
        return fail(lastErrorText(L"cannot list UniKey modules (is UniKey 32-bit? only UniKey x64 is supported)"));
    }
    MODULEENTRY32W me{};
    me.dwSize = sizeof(me);
    BOOL ok = Module32FirstW(snap, &me);
    CloseHandle(snap);
    if (!ok) return fail(lastErrorText(L"cannot read UniKey main module"));
    exePath_ = me.szExePath;

    if (!locateStateBlock(reinterpret_cast<uintptr_t>(me.modBaseAddr), me.modBaseSize)) {
        return fail(error_.empty() ? L"unsupported UniKey build: state block not found" : error_);
    }
    return true;
}

bool Bridge::validateStateBlock(uintptr_t block) {
    if (block < 0x10000) return false;
    unsigned char buf[kBlockProbe];
    if (!readRemote(block, buf, sizeof(buf))) return false;
    int viet;
    unsigned long long wnd;
    unsigned int msg;
    std::memcpy(&viet, buf + kOffVietKey, sizeof(viet));
    std::memcpy(&wnd, buf + kOffMainWnd, sizeof(wnd));
    std::memcpy(&msg, buf + kOffIconMsg, sizeof(msg));
    if (viet != 0 && viet != 1) return false;
    if (static_cast<HWND>(reinterpret_cast<void*>(static_cast<uintptr_t>(wnd))) != hwnd_) return false;
    if (msg < WM_USER || msg > 0xBFFF) return false;
    block_ = block;
    iconMsg_ = msg;
    return true;
}

bool Bridge::locateStateBlock(uintptr_t base, DWORD imageSize) {
    std::vector<unsigned char> hdr(0x1000);
    if (!readRemote(base, hdr.data(), hdr.size())) return fail(lastErrorText(L"cannot read UniKey image header"));

    LONG peOff;
    std::memcpy(&peOff, hdr.data() + 0x3c, sizeof(peOff));
    if (peOff <= 0 || peOff > 0xC00 || std::memcmp(hdr.data() + peOff, "PE\0\0", 4) != 0) {
        return fail(L"UniKey image header is not a PE file");
    }
    auto* fh = reinterpret_cast<IMAGE_FILE_HEADER*>(hdr.data() + peOff + 4);
    if (fh->Machine != IMAGE_FILE_MACHINE_AMD64) return fail(L"only UniKey x64 (UniKeyNT.exe 64-bit) is supported");
    auto* sec = reinterpret_cast<IMAGE_SECTION_HEADER*>(reinterpret_cast<unsigned char*>(fh) + sizeof(*fh) +
                                                        fh->SizeOfOptionalHeader);

    // 1) Signature scan in executable sections.
    for (WORD i = 0; i < fh->NumberOfSections; ++i) {
        const auto& s = sec[i];
        if (!(s.Characteristics & IMAGE_SCN_MEM_EXECUTE)) continue;
        DWORD size = s.Misc.VirtualSize;
        if (!size || s.VirtualAddress + size > imageSize) continue;
        std::vector<unsigned char> code(size);
        if (!readRemote(base + s.VirtualAddress, code.data(), size)) continue;
        for (size_t off = 0; off + kSignatureLen <= size; ++off) {
            if (code[off] != 0x48 || !matchAt(&code[off])) continue;
            int32_t disp;
            std::memcpy(&disp, &code[off + 3], sizeof(disp));
            uintptr_t global = base + s.VirtualAddress + off + 7 + static_cast<intptr_t>(disp);
            uintptr_t block = 0;
            if (readRemote(global, &block, sizeof(block)) && validateStateBlock(block)) return true;
        }
    }

    // 2) Fallback: any pointer in writable sections whose block points back
    //    to UniKey's main window.
    for (WORD i = 0; i < fh->NumberOfSections; ++i) {
        const auto& s = sec[i];
        if (!(s.Characteristics & IMAGE_SCN_MEM_WRITE)) continue;
        DWORD size = s.Misc.VirtualSize;
        if (!size || s.VirtualAddress + size > imageSize) continue;
        std::vector<unsigned char> data(size);
        if (!readRemote(base + s.VirtualAddress, data.data(), size)) continue;
        for (size_t off = 0; off + 8 <= size; off += 8) {
            uintptr_t p;
            std::memcpy(&p, &data[off], sizeof(p));
            if (p < 0x10000 || p > 0x7FFFFFFEFFFFull || (p & 7)) continue;
            if (validateStateBlock(p)) return true;
        }
    }
    error_ = L"unsupported UniKey build: state block not found";
    return false;
}

int Bridge::getState() {
    if (!ensure()) return -1;
    int viet = -1;
    if (!readRemote(block_ + kOffVietKey, &viet, sizeof(viet))) {
        fail(lastErrorText(L"cannot read UniKey state"));
        return -1;
    }
    return viet ? 1 : 0;
}

bool Bridge::toggle() {
    int before = getState();
    if (before < 0) return false;
    DWORD_PTR res = 0;
    if (!SendMessageTimeoutW(hwnd_, iconMsg_, kTrayIconId, WM_LBUTTONDOWN, SMTO_ABORTIFHUNG | SMTO_BLOCK, 2000,
                             &res)) {
        return fail(lastErrorText(L"UniKey did not answer the switch request"));
    }
    for (int i = 0; i < 20; ++i) {
        int now = getState();
        if (now < 0) return false;
        if (now != before) return true;
        Sleep(10);
    }
    error_ = L"UniKey ignored the switch request";
    return false;
}

bool Bridge::setState(InputMode mode) {
    int want = mode == InputMode::Vietnamese ? 1 : 0;
    int cur = getState();
    if (cur < 0) return false;
    return cur == want || toggle();
}

const wchar_t* modeName(int state) { return state == 1 ? L"vn" : state == 0 ? L"en" : L"?"; }

int parseMode(const std::wstring& in) {
    std::wstring s;
    for (wchar_t c : in) s += static_cast<wchar_t>(towlower(c));
    if (s == L"vn" || s == L"vi" || s == L"v" || s == L"on" || s == L"1" || s == L"viet" || s == L"vietnamese") return 1;
    if (s == L"en" || s == L"e" || s == L"off" || s == L"0" || s == L"eng" || s == L"english") return 0;
    return -1;
}

}  // namespace uk
