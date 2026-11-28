// Per-application rules, stored in ukpatch.ini next to UniKeyNT.exe:
//
//   [Apps]
//   code.exe=en             ; vn | en | off
//
//   vn  — switch to Vietnamese when the app gets focus
//   en  — switch to English when the app gets focus
//   off — exclude: English while the app has focus, a switch to V is undone
//
// Apps without a rule are left to UniKey 4.6 itself: with its PerAppMode
// option on, UniKey already remembers the V/E state of each process.
#pragma once

#include <windows.h>
#include <map>
#include <string>

namespace uk {

enum class AppRule { Vietnamese, English, Exclude };

const wchar_t* ruleName(AppRule r);                    // "vn" / "en" / "off"
bool parseRule(const std::wstring& s, AppRule* out);   // vn|en|off (+ aliases)

// Accepts vn/vi/v/on/1 and en/e/off/0 (case-insensitive). Returns -1 if unknown.
int parseMode(const std::wstring& s);
// "vn" / "en"
const wchar_t* modeName(int state);

struct AppConfig {
    std::map<std::wstring, AppRule> rules;  // key: lower-case exe file name

    bool load();
    bool save() const;
    static std::wstring path();
};

// Lower-case file name of a path ("C:\\X\\Code.exe" -> "code.exe").
std::wstring exeKey(const std::wstring& pathOrName);

// Directory of the process executable (UniKeyNT.exe), no trailing backslash.
std::wstring exeDir();

// Hidden window created by ukpatch.dll inside the running UniKey. The
// command line (UniKeyNT.exe --get ...) talks to it with SendMessage.
constexpr wchar_t kAgentClass[] = L"UniKeyPatch.Agent";
constexpr UINT kMsgGet = WM_APP + 10;     // -> 1 (V), 0 (E), -1 error
constexpr UINT kMsgSet = WM_APP + 11;     // wParam 1/0 -> new state or -1
constexpr UINT kMsgToggle = WM_APP + 12;  // -> new state or -1
constexpr UINT kMsgReload = WM_APP + 13;  // ukpatch.ini changed
constexpr UINT kMsgShowUi = WM_APP + 14;  // open the per-app settings window

}  // namespace uk
