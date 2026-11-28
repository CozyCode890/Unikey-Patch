// In-process access to UniKey 4.6's V/E state (ukpatch.dll runs inside
// UniKeyNT.exe).
//
// Layout reverse-engineered from UniKey 4.6 RC2 x64 (build 230919), matching
// SharedMem in the original GPL UniKey source:
//   * a global pointer to the state block, found via the code of
//     ModifyStatusIcon():  mov rdx,[rip+disp32] / mov dword [rsp+20h],4 /
//                          mov rax,[rdx+850h]
//   * block +0x000 int vietKey (1 = V, 0 = E)
//           +0x850 HWND hMainDlg ("UniKey MainWnd")
//           +0x858 UINT iconMsgId (tray callback message)
// Switching sends the tray icon's left-click message, so UniKey runs its own
// SwitchMode() (icon, sound, keyboard layout handling...).
#pragma once

#include <windows.h>

namespace uk {

// UniKey's main window in this process, or nullptr if not created (yet).
HWND findOwnMainWindow();

class UniKey {
public:
    // Locates the state block for mainWnd. False if this build is unknown.
    bool attach(HWND mainWnd);
    bool attached() const { return block_ != nullptr && IsWindow(wnd_); }
    HWND window() const { return wnd_; }

    int state() const;        // 1 = V, 0 = E, -1 = not attached
    int toggle();             // new state, or -1
    int set(int vietnamese);  // new state, or -1

private:
    unsigned char* block_ = nullptr;
    HWND wnd_ = nullptr;
    UINT iconMsg_ = 0;
};

}  // namespace uk
