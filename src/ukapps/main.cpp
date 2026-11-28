// ukapps — per-application V/E rules for UniKey 4.6, in the spirit of EVKey's
// "Ứng dụng" settings.
//
// Runs in the background (no tray icon of its own), watches which application
// has the focus and applies the rule configured for it (see appconfig.h).
//
//   ukapps.exe                start (if needed) and open the settings window
//   ukapps.exe --background   start without showing the window (autorun)
//   ukapps.exe --reload       make the running instance re-read ukapps.ini
//   ukapps.exe --quit         stop the running instance
#include <windows.h>
#include <shellapi.h>
#include <commctrl.h>
#include <commdlg.h>

#include <algorithm>
#include <set>
#include <string>
#include <vector>

#include "appconfig.h"
#include "resource.h"
#include "ukbridge.h"

namespace {

constexpr wchar_t kMutexName[] = L"Local\\UniKeyPatch.ukapps.single";
constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kRunValue[] = L"UniKeyPatch.ukapps";

constexpr UINT_PTR kTimerApply = 1;    // debounce after a focus change
constexpr UINT_PTR kTimerExclude = 2;  // keep English in excluded apps
constexpr UINT_PTR kTimerStatus = 3;   // refresh status line in the dialog
// Run after UniKey's own PerAppMode restore so that our rule wins.
constexpr UINT kApplyDelayMs = 80;
constexpr UINT kExcludePollMs = 150;

// Windows that get the focus briefly while switching apps; ignoring them
// keeps "current app" meaningful (taskbar click, Alt+Tab, Start, menus...).
const wchar_t* const kIgnoredClasses[] = {
    L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd", L"NotifyIconOverflowWindow",
    L"TopLevelWindowForOverflowXamlIsland", L"XamlExplorerHostIslandWindow", L"MultitaskingViewFrame",
    L"ForegroundStaging", L"TaskSwitcherWnd", L"#32768",
};
const wchar_t* const kIgnoredProcesses[] = {
    L"unikeynt.exe", L"searchhost.exe", L"startmenuexperiencehost.exe", L"shellexperiencehost.exe",
    L"lockapp.exe", L"searchapp.exe",
};

struct ModeChoice {
    uk::AppRule rule;
    const wchar_t* label;
};
const ModeChoice kModes[] = {
    {uk::AppRule::Vietnamese, L"Bật tiếng Việt (V)"},
    {uk::AppRule::English, L"Tắt tiếng Việt (E)"},
    {uk::AppRule::Exclude, L"Loại trừ – luôn tiếng Anh, không cho bật V"},
};

const wchar_t* ruleLabel(uk::AppRule r) {
    for (const auto& m : kModes)
        if (m.rule == r) return m.label;
    return L"?";
}

std::wstring processExe(DWORD pid) {
    std::wstring result;
    if (HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
        wchar_t buf[MAX_PATH * 2];
        DWORD n = static_cast<DWORD>(std::size(buf));
        if (QueryFullProcessImageNameW(h, 0, buf, &n)) result = uk::exeKey(buf);
        CloseHandle(h);
    }
    return result;
}

class App {
public:
    int run(HINSTANCE inst, bool showUi);

private:
    static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
    static void CALLBACK WinEventProc(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD);
    static INT_PTR CALLBACK DlgProc(HWND, UINT, WPARAM, LPARAM);

    LRESULT onMessage(UINT, WPARAM, LPARAM);
    void applyForeground(bool force);
    void enforceExclude();
    std::wstring appOf(HWND w);

    void showDialog();
    INT_PTR onDialog(HWND, UINT, WPARAM, LPARAM);
    void dlgInit(HWND);
    void dlgFillApps(HWND);
    void dlgFillRules(HWND);
    void dlgAdd(HWND);
    void dlgRemove(HWND);
    void dlgBrowse(HWND);
    void dlgSelectRule(HWND);
    void dlgStatus(HWND, const std::wstring& extra = L"");
    void saveAndApply();

    static bool autorunEnabled();
    static void setAutorun(bool on);

    HINSTANCE inst_ = nullptr;
    HWND wnd_ = nullptr;
    HWND dlg_ = nullptr;
    HWINEVENTHOOK hook_ = nullptr;
    uk::Bridge bridge_;
    uk::AppConfig cfg_;
    std::wstring current_;  // app (exe key) that has the focus
    bool exclude_ = false;  // current_ has an "off" rule
};

App* g_app = nullptr;

int App::run(HINSTANCE inst, bool showUi) {
    inst_ = inst;
    cfg_.load();

    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.lpszClassName = uk::kDaemonClass;
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(IDI_APP));
    RegisterClassExW(&wc);
    // Hidden top-level window (not message-only, so FindWindow can see it).
    wnd_ = CreateWindowExW(WS_EX_TOOLWINDOW, uk::kDaemonClass, L"ukapps", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
                           inst, nullptr);
    if (!wnd_) return 1;

    hook_ = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, WinEventProc, 0, 0,
                            WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    applyForeground(true);
    if (showUi) showDialog();

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (dlg_ && IsDialogMessageW(dlg_, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (hook_) UnhookWinEvent(hook_);
    return 0;
}

LRESULT CALLBACK App::WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (g_app && g_app->wnd_ == h) return g_app->onMessage(m, w, l);
    return DefWindowProcW(h, m, w, l);
}

void CALLBACK App::WinEventProc(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD) {
    // Debounce: Alt+Tab etc. fire several events; act once things settle,
    // and after UniKey has applied its own per-app state.
    if (g_app) SetTimer(g_app->wnd_, kTimerApply, kApplyDelayMs, nullptr);
}

LRESULT App::onMessage(UINT m, WPARAM w, LPARAM l) {
    switch (m) {
        case WM_TIMER:
            if (w == kTimerApply) {
                KillTimer(wnd_, kTimerApply);
                applyForeground(false);
            } else if (w == kTimerExclude) {
                enforceExclude();
            }
            return 0;
        case uk::kMsgReload:
            cfg_.load();
            if (dlg_) dlgFillRules(dlg_);
            applyForeground(true);
            return 0;
        case uk::kMsgShowUi:
            showDialog();
            return 0;
        case uk::kMsgQuit:
        case WM_CLOSE:
            DestroyWindow(wnd_);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(wnd_, m, w, l);
}

std::wstring App::appOf(HWND w) {
    if (!w) return L"";
    wchar_t cls[128] = {};
    GetClassNameW(w, cls, static_cast<int>(std::size(cls)));
    for (auto c : kIgnoredClasses)
        if (!wcscmp(cls, c)) return L"";
    DWORD pid = 0;
    GetWindowThreadProcessId(w, &pid);
    if (!pid || pid == GetCurrentProcessId()) return L"";
    std::wstring exe = processExe(pid);
    for (auto p : kIgnoredProcesses)
        if (exe == p) return L"";
    return exe;
}

void App::applyForeground(bool force) {
    std::wstring exe = appOf(GetForegroundWindow());
    if (exe.empty()) return;          // transient shell window: keep state
    if (exe == current_ && !force) return;  // same app, new window: keep manual choice
    current_ = exe;
    exclude_ = false;
    KillTimer(wnd_, kTimerExclude);

    auto it = cfg_.rules.find(exe);
    if (it == cfg_.rules.end()) return;  // no rule: UniKey's PerAppMode decides
    if (!bridge_.ensure()) return;       // UniKey not running
    switch (it->second) {
        case uk::AppRule::Vietnamese: bridge_.setState(uk::InputMode::Vietnamese); break;
        case uk::AppRule::English: bridge_.setState(uk::InputMode::English); break;
        case uk::AppRule::Exclude:
            bridge_.setState(uk::InputMode::English);
            exclude_ = true;
            SetTimer(wnd_, kTimerExclude, kExcludePollMs, nullptr);
            break;
    }
}

void App::enforceExclude() {
    if (!exclude_) {
        KillTimer(wnd_, kTimerExclude);
        return;
    }
    std::wstring exe = appOf(GetForegroundWindow());
    if (!exe.empty() && exe != current_) return;  // focus change pending
    if (bridge_.ensure() && bridge_.getState() == 1) bridge_.setState(uk::InputMode::English);
}

// ---------------------------------------------------------------- dialog ---

void App::showDialog() {
    if (!dlg_) {
        dlg_ = CreateDialogParamW(inst_, MAKEINTRESOURCEW(IDD_SETTINGS), nullptr, DlgProc, 0);
        if (!dlg_) return;
    }
    ShowWindow(dlg_, SW_SHOWNORMAL);
    SetForegroundWindow(dlg_);
}

INT_PTR CALLBACK App::DlgProc(HWND d, UINT m, WPARAM w, LPARAM l) {
    return g_app ? g_app->onDialog(d, m, w, l) : FALSE;
}

INT_PTR App::onDialog(HWND d, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
        case WM_INITDIALOG:
            dlgInit(d);
            return TRUE;
        case WM_TIMER:
            if (w == kTimerStatus) dlgStatus(d);
            return TRUE;
        case WM_NOTIFY: {
            auto* hdr = reinterpret_cast<NMHDR*>(l);
            if (hdr->idFrom == IDC_LIST && hdr->code == LVN_ITEMCHANGED) {
                auto* nm = reinterpret_cast<NMLISTVIEW*>(l);
                if ((nm->uNewState & LVIS_SELECTED) && !(nm->uOldState & LVIS_SELECTED)) dlgSelectRule(d);
            } else if (hdr->idFrom == IDC_LIST && hdr->code == LVN_KEYDOWN &&
                       reinterpret_cast<NMLVKEYDOWN*>(l)->wVKey == VK_DELETE) {
                dlgRemove(d);
            }
            return TRUE;
        }
        case WM_COMMAND:
            switch (LOWORD(w)) {
                case IDC_APP:
                    if (HIWORD(w) == CBN_DROPDOWN) dlgFillApps(d);
                    return TRUE;
                case IDC_BROWSE: dlgBrowse(d); return TRUE;
                case IDC_ADD: dlgAdd(d); return TRUE;
                case IDC_REMOVE: dlgRemove(d); return TRUE;
                case IDC_AUTORUN:
                    setAutorun(IsDlgButtonChecked(d, IDC_AUTORUN) == BST_CHECKED);
                    CheckDlgButton(d, IDC_AUTORUN, autorunEnabled() ? BST_CHECKED : BST_UNCHECKED);
                    return TRUE;
                case IDC_QUIT:
                    DestroyWindow(d);
                    PostMessageW(wnd_, uk::kMsgQuit, 0, 0);
                    return TRUE;
                case IDCANCEL:
                    DestroyWindow(d);
                    return TRUE;
            }
            break;
        case WM_DESTROY:
            KillTimer(d, kTimerStatus);
            dlg_ = nullptr;
            return TRUE;
    }
    return FALSE;
}

void App::dlgInit(HWND d) {
    HICON icon = LoadIconW(inst_, MAKEINTRESOURCEW(IDI_APP));
    SendMessageW(d, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(icon));
    SendMessageW(d, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(icon));

    HWND mode = GetDlgItem(d, IDC_MODE);
    for (const auto& m : kModes) SendMessageW(mode, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(m.label));
    SendMessageW(mode, CB_SETCURSEL, 1, 0);  // default: English

    HWND list = GetDlgItem(d, IDC_LIST);
    ListView_SetExtendedListViewStyle(list, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    RECT rc;
    GetClientRect(list, &rc);
    int w1 = (rc.right - rc.left) * 42 / 100;
    LVCOLUMNW col{};
    col.mask = LVCF_TEXT | LVCF_WIDTH;
    col.cx = w1;
    col.pszText = const_cast<wchar_t*>(L"Ứng dụng");
    ListView_InsertColumn(list, 0, &col);
    col.cx = (rc.right - rc.left) - w1 - GetSystemMetrics(SM_CXVSCROLL);
    col.pszText = const_cast<wchar_t*>(L"Chế độ");
    ListView_InsertColumn(list, 1, &col);

    SendDlgItemMessageW(d, IDC_APP, CB_LIMITTEXT, MAX_PATH, 0);
    CheckDlgButton(d, IDC_AUTORUN, autorunEnabled() ? BST_CHECKED : BST_UNCHECKED);
    dlgFillApps(d);
    dlgFillRules(d);
    dlgStatus(d);
    SetTimer(d, kTimerStatus, 1000, nullptr);
}

void App::dlgFillApps(HWND d) {
    // Apps that currently have a visible top-level window.
    std::set<std::wstring> apps;
    EnumWindows(
        [](HWND w, LPARAM p) -> BOOL {
            if (!IsWindowVisible(w) || GetWindow(w, GW_OWNER) || GetWindowTextLengthW(w) == 0) return TRUE;
            if (GetWindowLongPtrW(w, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) return TRUE;
            DWORD pid = 0;
            GetWindowThreadProcessId(w, &pid);
            if (pid == GetCurrentProcessId()) return TRUE;
            std::wstring exe = processExe(pid);
            if (!exe.empty()) reinterpret_cast<std::set<std::wstring>*>(p)->insert(exe);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&apps));

    HWND combo = GetDlgItem(d, IDC_APP);
    wchar_t text[MAX_PATH + 1] = {};
    GetWindowTextW(combo, text, MAX_PATH);
    SendMessageW(combo, CB_RESETCONTENT, 0, 0);
    for (const auto& a : apps) SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(a.c_str()));
    SetWindowTextW(combo, text);
}

void App::dlgFillRules(HWND d) {
    HWND list = GetDlgItem(d, IDC_LIST);
    ListView_DeleteAllItems(list);
    int i = 0;
    for (const auto& [exe, rule] : cfg_.rules) {
        LVITEMW it{};
        it.mask = LVIF_TEXT;
        it.iItem = i++;
        it.pszText = const_cast<wchar_t*>(exe.c_str());
        int idx = ListView_InsertItem(list, &it);
        ListView_SetItemText(list, idx, 1, const_cast<wchar_t*>(ruleLabel(rule)));
    }
}

void App::dlgSelectRule(HWND d) {
    HWND list = GetDlgItem(d, IDC_LIST);
    int sel = ListView_GetNextItem(list, -1, LVNI_SELECTED);
    if (sel < 0) return;
    wchar_t exe[MAX_PATH] = {};
    ListView_GetItemText(list, sel, 0, exe, MAX_PATH);
    SetDlgItemTextW(d, IDC_APP, exe);
    auto it = cfg_.rules.find(exe);
    if (it == cfg_.rules.end()) return;
    for (int i = 0; i < static_cast<int>(std::size(kModes)); ++i)
        if (kModes[i].rule == it->second) SendDlgItemMessageW(d, IDC_MODE, CB_SETCURSEL, i, 0);
}

void App::dlgAdd(HWND d) {
    wchar_t text[MAX_PATH + 1] = {};
    GetDlgItemTextW(d, IDC_APP, text, MAX_PATH);
    std::wstring exe = uk::exeKey(text);
    if (exe.empty()) {
        dlgStatus(d, L"Hãy nhập hoặc chọn một ứng dụng.");
        SetFocus(GetDlgItem(d, IDC_APP));
        return;
    }
    int mode = static_cast<int>(SendDlgItemMessageW(d, IDC_MODE, CB_GETCURSEL, 0, 0));
    if (mode < 0) mode = 1;
    cfg_.rules[exe] = kModes[mode].rule;
    saveAndApply();
    dlgFillRules(d);
    LVFINDINFOW fi{LVFI_STRING, exe.c_str()};
    HWND list = GetDlgItem(d, IDC_LIST);
    int idx = ListView_FindItem(list, -1, &fi);
    if (idx >= 0) {
        ListView_SetItemState(list, idx, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        ListView_EnsureVisible(list, idx, FALSE);
    }
    dlgStatus(d, L"Đã lưu: " + exe);
}

void App::dlgRemove(HWND d) {
    HWND list = GetDlgItem(d, IDC_LIST);
    int sel = ListView_GetNextItem(list, -1, LVNI_SELECTED);
    if (sel < 0) {
        dlgStatus(d, L"Chọn một dòng trong danh sách để xóa.");
        return;
    }
    wchar_t exe[MAX_PATH] = {};
    ListView_GetItemText(list, sel, 0, exe, MAX_PATH);
    cfg_.rules.erase(exe);
    saveAndApply();
    dlgFillRules(d);
    dlgStatus(d, std::wstring(L"Đã xóa: ") + exe);
}

void App::dlgBrowse(HWND d) {
    wchar_t file[MAX_PATH] = {};
    OPENFILENAMEW ofn{sizeof(ofn)};
    ofn.hwndOwner = d;
    ofn.lpstrFilter = L"Ứng dụng (*.exe)\0*.exe\0Tất cả\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY;
    if (GetOpenFileNameW(&ofn)) SetDlgItemTextW(d, IDC_APP, uk::exeKey(file).c_str());
}

void App::dlgStatus(HWND d, const std::wstring& extra) {
    std::wstring s;
    int st = bridge_.ensure() ? bridge_.getState() : -1;
    if (st < 0) {
        s = L"Không kết nối được UniKey: " + bridge_.lastError();
    } else {
        s = st ? L"UniKey: đang gõ tiếng Việt (V)" : L"UniKey: đang gõ tiếng Anh (E)";
    }
    static std::wstring lastExtra;
    static ULONGLONG lastExtraAt = 0;
    if (!extra.empty()) {
        lastExtra = extra;
        lastExtraAt = GetTickCount64();
    }
    if (!lastExtra.empty() && GetTickCount64() - lastExtraAt < 4000) s = lastExtra + L"  ·  " + s;
    SetDlgItemTextW(d, IDC_STATUS, s.c_str());
}

void App::saveAndApply() {
    if (!cfg_.save()) MessageBoxW(dlg_, (L"Không ghi được " + uk::AppConfig::path()).c_str(), L"ukapps", MB_ICONERROR);
    // current_ is the app that had focus before the dialog; re-apply to it.
    current_.clear();
}

bool App::autorunEnabled() {
    wchar_t buf[1024];
    DWORD size = sizeof(buf);
    return RegGetValueW(HKEY_CURRENT_USER, kRunKey, kRunValue, RRF_RT_REG_SZ, nullptr, buf, &size) == ERROR_SUCCESS;
}

void App::setAutorun(bool on) {
    HKEY key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS) return;
    if (on) {
        wchar_t exe[MAX_PATH * 2];
        GetModuleFileNameW(nullptr, exe, static_cast<DWORD>(std::size(exe)));
        std::wstring cmd = L"\"" + std::wstring(exe) + L"\" --background";
        RegSetValueExW(key, kRunValue, 0, REG_SZ, reinterpret_cast<const BYTE*>(cmd.c_str()),
                       static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t)));
    } else {
        RegDeleteValueW(key, kRunValue);
    }
    RegCloseKey(key);
}

bool hasArg(const wchar_t* arg) {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    bool found = false;
    for (int i = 1; i < argc && !found; ++i) found = !_wcsicmp(argv[i], arg);
    LocalFree(argv);
    return found;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, LPWSTR, int) {
    const bool quit = hasArg(L"--quit");
    const bool reload = hasArg(L"--reload");
    const bool background = hasArg(L"--background");

    HANDLE mutex = CreateMutexW(nullptr, TRUE, kMutexName);
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        // Hand the request to the running instance.
        HWND other = nullptr;
        for (int i = 0; i < 20 && !(other = FindWindowW(uk::kDaemonClass, nullptr)); ++i) Sleep(50);
        if (other) {
            DWORD pid = 0;
            GetWindowThreadProcessId(other, &pid);
            AllowSetForegroundWindow(pid);
            PostMessageW(other, quit ? uk::kMsgQuit : reload ? uk::kMsgReload : uk::kMsgShowUi, 0, 0);
        }
        if (mutex) CloseHandle(mutex);
        return 0;
    }
    if (quit || reload) {  // nothing running
        if (mutex) CloseHandle(mutex);
        return 0;
    }

    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);

    App app;
    g_app = &app;
    int rc = app.run(inst, !background);
    g_app = nullptr;
    if (mutex) {
        ReleaseMutex(mutex);
        CloseHandle(mutex);
    }
    return rc;
}
