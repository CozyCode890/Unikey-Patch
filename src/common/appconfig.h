// Per-application rules shared by ukapps (daemon + settings dialog) and
// ukctl (command line). Stored in ukapps.ini next to the executables:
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

struct AppConfig {
    std::map<std::wstring, AppRule> rules;  // key: lower-case exe file name

    bool load();
    bool save() const;
    static std::wstring path();
};

// Lower-case file name of a path ("C:\\X\\Code.exe" -> "code.exe").
std::wstring exeKey(const std::wstring& pathOrName);

// Directory of the running executable, without trailing backslash.
std::wstring moduleDir();

// ukapps daemon window, used by ukctl and the dialog to notify it.
constexpr wchar_t kDaemonClass[] = L"UniKeyPatch.ukapps";
constexpr UINT kMsgReload = WM_APP + 1;   // config file changed
constexpr UINT kMsgShowUi = WM_APP + 2;   // open settings dialog
constexpr UINT kMsgQuit = WM_APP + 3;     // stop the daemon

}  // namespace uk
