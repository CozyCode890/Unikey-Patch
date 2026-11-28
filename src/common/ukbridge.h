// ukbridge — read and switch the Vietnamese/English state of a running
// UniKey 4.6 (x64) from another process, without patching UniKey.
//
// How it works (reverse-engineered from UniKey 4.6 RC2 build 230919, and
// matching the layout of SharedMem in the original GPL UniKey source):
//   * UniKey keeps a pointer to its state block in a global variable. We find
//     that global by scanning UniKey's .text for the instruction sequence of
//     ModifyStatusIcon():
//         mov  rdx, [rip+disp32]          ; 48 8B 15 xx xx xx xx
//         mov  dword [rsp+20h], 4         ; C7 44 24 20 04 00 00 00
//         mov  rax, [rdx+850h]            ; 48 8B 82 50 08 00 00
//   * state block: +0x000 int vietKey (1 = V, 0 = E)
//                  +0x850 HWND hMainDlg ("UniKey MainWnd")
//                  +0x858 UINT iconMsgId (tray callback message, 0x401)
//   * Switching is done exactly like a left click on the tray icon:
//         SendMessage(hMainDlg, iconMsgId, 0, WM_LBUTTONDOWN)
//     so UniKey runs its own SwitchMode() (icon, sound, layout handling...).
//
// The located pointer is validated against the real window handle, so a
// different UniKey build either works or fails cleanly — it never writes into
// UniKey's memory.
#pragma once

#include <windows.h>
#include <string>

namespace uk {

enum class InputMode { English = 0, Vietnamese = 1 };

class Bridge {
public:
    Bridge() = default;
    ~Bridge();
    Bridge(const Bridge&) = delete;
    Bridge& operator=(const Bridge&) = delete;

    // Finds UniKey and locates its state block. Returns false with a
    // human-readable message in lastError() on failure.
    bool connect();
    // True when connected and UniKey is still the same running instance.
    bool alive() const;
    // connect() if not alive().
    bool ensure();
    void disconnect();

    // Returns 1 (Vietnamese), 0 (English) or -1 on error.
    int getState();
    bool setState(InputMode mode);
    bool toggle();

    DWORD pid() const { return pid_; }
    HWND window() const { return hwnd_; }
    UINT iconMessage() const { return iconMsg_; }
    const std::wstring& exePath() const { return exePath_; }
    const std::wstring& lastError() const { return error_; }

private:
    bool fail(const std::wstring& msg);
    bool readRemote(uintptr_t addr, void* buf, size_t size);
    bool locateStateBlock(uintptr_t base, DWORD imageSize);
    bool validateStateBlock(uintptr_t block);

    HANDLE proc_ = nullptr;
    HWND hwnd_ = nullptr;
    DWORD pid_ = 0;
    uintptr_t block_ = 0;
    UINT iconMsg_ = 0;
    std::wstring exePath_;
    std::wstring error_;
};

// "vn" / "en"
const wchar_t* modeName(int state);
// Accepts vn/vi/v/on/1 and en/e/off/0 (case-insensitive). Returns -1 if unknown.
int parseMode(const std::wstring& s);

}  // namespace uk
