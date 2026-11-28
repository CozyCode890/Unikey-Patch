// The agent runs on its own thread inside UniKeyNT.exe:
//   * a hidden window (class kAgentClass) that answers the command line
//     (UniKeyNT.exe --get / --set / --toggle ...),
//   * per-application V/E rules applied on focus change (EVKey-style),
//   * an extra item in UniKey's tray menu that opens the rules window.
#include "agent.h"

#include <commctrl.h>
#include <objbase.h>
#include <windowsx.h>

#include <iterator>
#include <set>
#include <string>

#include "appconfig.h"
#include "resource.h"
#include "unikey.h"

namespace uk {
namespace {

constexpr UINT_PTR kTimerApply = 1;    // debounce after a focus change
constexpr UINT_PTR kTimerExclude = 2;  // keep English in excluded apps
constexpr UINT_PTR kTimerStatus = 3;   // dialog status line
constexpr UINT kApplyDelayMs = 80;     // after UniKey's own PerAppMode restore
constexpr UINT kExcludePollMs = 150;

constexpr UINT kMenuConfigId = 40002;  // "Configuration..." in UniKey's tray menu
constexpr UINT kMenuPerAppId = 0xE1A0; // our item

// Windows that get the focus briefly while switching apps.
const wchar_t* const kIgnoredClasses[] = {
    L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd", L"NotifyIconOverflowWindow",
    L"TopLevelWindowForOverflowXamlIsland", L"XamlExplorerHostIslandWindow", L"MultitaskingViewFrame",
    L"ForegroundStaging", L"TaskSwitcherWnd", L"#32768",
};
const wchar_t* const kIgnoredProcesses[] = {
    L"searchhost.exe", L"startmenuexperiencehost.exe", L"shellexperiencehost.exe", L"lockapp.exe", L"searchapp.exe",
};

struct ModeChoice {
    AppRule rule;
    const wchar_t* label;
};
const ModeChoice kModes[] = {
    {AppRule::Vietnamese, L"Bật tiếng Việt (V)"},
    {AppRule::English, L"Tắt tiếng Việt (E)"},
    {AppRule::Exclude, L"Loại trừ – luôn tiếng Anh, không cho bật V"},
};

const wchar_t* ruleLabel(AppRule r) {
    for (const auto& m : kModes)
        if (m.rule == r) return m.label;
    return L"?";
}

std::wstring processExe(DWORD pid) {
    std::wstring result;
    if (HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
        wchar_t buf[MAX_PATH * 2];
        DWORD n = static_cast<DWORD>(std::size(buf));
        if (QueryFullProcessImageNameW(h, 0, buf, &n)) result = exeKey(buf);
        CloseHandle(h);
    }
    return result;
}

bool vietGui() {
    DWORD v = 1, size = sizeof(v);
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\PkLong\\UniKey", L"VietGUI", RRF_RT_REG_DWORD, nullptr, &v, &size);
    return v != 0;
}

class Agent {
public:
    void run();
    HWND window() const { return wnd_; }
    BOOL trackPopupMenu(HMENU, UINT, int, int, int, HWND, const RECT*);

private:
    static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
    static void CALLBACK WinEventProc(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD);
    static INT_PTR CALLBACK DlgProc(HWND, UINT, WPARAM, LPARAM);

    LRESULT onMessage(UINT, WPARAM, LPARAM);
    bool ensureUniKey();
    void applyForeground(bool force);
    void enforceExclude();
    std::wstring appOf(HWND w);
    void hookTrayMenu();

    void showDialog();
    INT_PTR onDialog(HWND, UINT, WPARAM, LPARAM);
    void dlgInit(HWND);
    void dlgFillApps(HWND);
    void dlgFillRules(HWND);
    void dlgAdd(HWND);
    void dlgRemove(HWND);
    void dlgSelectRule(HWND);
    void dlgStatus(HWND, const std::wstring& extra = L"");
    bool finderStart(HWND, POINT clientPt);
    void finderTrack(HWND);
    void finderEnd(HWND, bool accept);

    HWND wnd_ = nullptr;
    bool finding_ = false;           // dragging the finder crosshair
    std::wstring findingExe_;        // app under the cursor while dragging
    HWND dlg_ = nullptr;
    UniKey unikey_;
    AppConfig cfg_;
    std::wstring current_;
    bool exclude_ = false;
    std::wstring statusExtra_;
    ULONGLONG statusExtraAt_ = 0;
};

Agent g_agent;
HINSTANCE g_dll = nullptr;

using TrackPopupMenuFn = BOOL(WINAPI*)(HMENU, UINT, int, int, int, HWND, const RECT*);
TrackPopupMenuFn g_origTrackPopupMenu = nullptr;

BOOL WINAPI HookTrackPopupMenu(HMENU m, UINT f, int x, int y, int r, HWND w, const RECT* rc) {
    return g_agent.trackPopupMenu(m, f, x, y, r, w, rc);
}

// Replace UniKeyNT.exe's import of user32!TrackPopupMenu.
void patchIat(const char* dll, const char* func, void* hook, void** orig) {
    auto* base = reinterpret_cast<unsigned char*>(GetModuleHandleW(nullptr));
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
    const auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    for (auto* d = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress); d->Name; ++d) {
        if (lstrcmpiA(reinterpret_cast<char*>(base + d->Name), dll) != 0 || !d->OriginalFirstThunk) continue;
        auto* names = reinterpret_cast<IMAGE_THUNK_DATA64*>(base + d->OriginalFirstThunk);
        auto* iat = reinterpret_cast<IMAGE_THUNK_DATA64*>(base + d->FirstThunk);
        for (; names->u1.AddressOfData; ++names, ++iat) {
            if (IMAGE_SNAP_BY_ORDINAL64(names->u1.Ordinal)) continue;
            auto* ibn = reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData);
            if (lstrcmpA(reinterpret_cast<char*>(ibn->Name), func) != 0) continue;
            DWORD old;
            VirtualProtect(&iat->u1.Function, sizeof(iat->u1.Function), PAGE_READWRITE, &old);
            *orig = reinterpret_cast<void*>(iat->u1.Function);
            iat->u1.Function = reinterpret_cast<ULONGLONG>(hook);
            VirtualProtect(&iat->u1.Function, sizeof(iat->u1.Function), old, &old);
            return;
        }
    }
}

// ------------------------------------------- button in UniKey's own dialog ---
// UniKey's configuration dialog (resource 129) has a "Per-app On/Off Mode"
// checkbox (id 1041, UniKey's PerAppMode). Like the "..." button next to the
// input method box, we put a "..." button right of that checkbox which opens
// the per-app rules window. Everything here runs on UniKey's UI thread.

constexpr int kCfgPerAppCheck = 1041;  // "Per-app On/Off Mode"
constexpr int kCfgWinSpace = 1005;     // "WIN + SPACE" radio: identifies dialog 129
constexpr int kCfgDotsButton = 1105;   // existing "..." button, used as size template
constexpr int kCfgOurButton = 0xE1A1;
HHOOK g_cbtHook = nullptr;

LRESULT CALLBACK ConfigDialogSubclass(HWND d, UINT m, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR) {
    if (m == WM_COMMAND && LOWORD(w) == kCfgOurButton && HIWORD(w) == BN_CLICKED) {
        if (HWND a = g_agent.window()) PostMessageW(a, kMsgShowUi, 0, 0);
        return 0;
    }
    if (m == WM_NCDESTROY) RemoveWindowSubclass(d, ConfigDialogSubclass, id);
    return DefSubclassProc(d, m, w, l);
}

void addButtonToConfigDialog(HWND d) {
    HWND check = GetDlgItem(d, kCfgPerAppCheck);
    if (!check || !GetDlgItem(d, kCfgWinSpace) || GetDlgItem(d, kCfgOurButton)) return;

    RECT rc, dots{};
    GetWindowRect(check, &rc);
    MapWindowPoints(nullptr, d, reinterpret_cast<POINT*>(&rc), 2);
    if (HWND t = GetDlgItem(d, kCfgDotsButton)) GetWindowRect(t, &dots);
    int bw = dots.right - dots.left, bh = dots.bottom - dots.top;
    if (bw <= 0 || bh <= 0) {  // fallback: 19x14 dialog units
        RECT du{0, 0, 19, 14};
        MapDialogRect(d, &du);
        bw = du.right;
        bh = du.bottom;
    }
    const int gap = bw / 6;
    const int checkW = (rc.right - rc.left) - bw - gap;
    if (checkW < bw) return;  // no room
    SetWindowPos(check, nullptr, 0, 0, checkW, rc.bottom - rc.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);

    const int y = rc.top + ((rc.bottom - rc.top) - bh) / 2;
    HWND btn = CreateWindowExW(0, L"BUTTON", L"...", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                               rc.left + checkW + gap, y, bw, bh, d, reinterpret_cast<HMENU>(kCfgOurButton), g_dll,
                               nullptr);
    if (!btn) return;
    SendMessageW(btn, WM_SETFONT, SendMessageW(d, WM_GETFONT, 0, 0), TRUE);
    SetWindowPos(btn, check, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);  // tab order after checkbox

    if (HWND tip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_ALWAYSTIP, 0, 0, 0, 0, d,
                                   nullptr, g_dll, nullptr)) {
        TTTOOLINFOW ti{};
        ti.cbSize = sizeof(ti);
        ti.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
        ti.hwnd = d;
        ti.uId = reinterpret_cast<UINT_PTR>(btn);
        ti.lpszText = const_cast<wchar_t*>(vietGui() ? L"Bật/tắt theo ứng dụng..." : L"Per-app V/E rules...");
        SendMessageW(tip, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&ti));
    }
    SetWindowSubclass(d, ConfigDialogSubclass, 1, 0);
}

LRESULT CALLBACK CbtProc(int code, WPARAM w, LPARAM l) {
    if (code == HCBT_ACTIVATE) addButtonToConfigDialog(reinterpret_cast<HWND>(w));
    return CallNextHookEx(g_cbtHook, code, w, l);
}

// ------------------------------------------------------------------ agent ---

void Agent::run() {
    // Wait for UniKey to create its main window. A second UniKey instance
    // never does (it exits), so its agent just idles until then.
    HWND mainWnd;
    while (!(mainWnd = findOwnMainWindow())) Sleep(100);
    unikey_.attach(mainWnd);
    hookTrayMenu();
    // Watch UniKey's UI thread for its configuration dialog (see above).
    g_cbtHook = SetWindowsHookExW(WH_CBT, CbtProc, g_dll, GetWindowThreadProcessId(mainWnd, nullptr));
    cfg_.load();

    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = g_dll;
    wc.lpszClassName = kAgentClass;
    RegisterClassExW(&wc);
    wnd_ = CreateWindowExW(WS_EX_TOOLWINDOW, kAgentClass, L"UniKeyPatch", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
                           g_dll, nullptr);
    if (!wnd_) return;

    HWINEVENTHOOK hook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, WinEventProc, 0, 0,
                                         WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    applyForeground(true);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (dlg_ && IsDialogMessageW(dlg_, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (hook) UnhookWinEvent(hook);
}

bool Agent::ensureUniKey() {
    if (unikey_.attached()) return true;
    HWND w = findOwnMainWindow();
    return w && unikey_.attach(w);
}

LRESULT CALLBACK Agent::WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (g_agent.wnd_ == h) return g_agent.onMessage(m, w, l);
    return DefWindowProcW(h, m, w, l);
}

void CALLBACK Agent::WinEventProc(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD) {
    SetTimer(g_agent.wnd_, kTimerApply, kApplyDelayMs, nullptr);
}

LRESULT Agent::onMessage(UINT m, WPARAM w, LPARAM l) {
    switch (m) {
        case kMsgGet:
            return ensureUniKey() ? unikey_.state() : -1;
        case kMsgSet:
            return ensureUniKey() ? unikey_.set(w ? 1 : 0) : -1;
        case kMsgToggle:
            return ensureUniKey() ? unikey_.toggle() : -1;
        case kMsgReload:
            cfg_.load();
            if (dlg_) dlgFillRules(dlg_);
            applyForeground(true);
            return 1;
        case kMsgShowUi:
            showDialog();
            return 1;
        case WM_TIMER:
            if (w == kTimerApply) {
                KillTimer(wnd_, kTimerApply);
                applyForeground(false);
            } else if (w == kTimerExclude) {
                enforceExclude();
            }
            return 0;
    }
    return DefWindowProcW(wnd_, m, w, l);
}

std::wstring Agent::appOf(HWND w) {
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

void Agent::applyForeground(bool force) {
    std::wstring exe = appOf(GetForegroundWindow());
    if (exe.empty()) return;                // transient shell window: keep state
    if (exe == current_ && !force) return;  // same app, new window: keep manual choice
    current_ = exe;
    exclude_ = false;
    KillTimer(wnd_, kTimerExclude);

    auto it = cfg_.rules.find(exe);
    if (it == cfg_.rules.end() || !ensureUniKey()) return;  // no rule: UniKey's PerAppMode decides
    switch (it->second) {
        case AppRule::Vietnamese: unikey_.set(1); break;
        case AppRule::English: unikey_.set(0); break;
        case AppRule::Exclude:
            unikey_.set(0);
            exclude_ = true;
            SetTimer(wnd_, kTimerExclude, kExcludePollMs, nullptr);
            break;
    }
}

void Agent::enforceExclude() {
    if (!exclude_) {
        KillTimer(wnd_, kTimerExclude);
        return;
    }
    std::wstring exe = appOf(GetForegroundWindow());
    if (!exe.empty() && exe != current_) return;  // focus change pending
    if (unikey_.state() == 1) unikey_.set(0);
}

// --------------------------------------------------------------- tray menu ---

void Agent::hookTrayMenu() {
    patchIat("USER32.dll", "TrackPopupMenu", reinterpret_cast<void*>(HookTrackPopupMenu),
             reinterpret_cast<void**>(&g_origTrackPopupMenu));
}

// Runs on UniKey's UI thread.
BOOL Agent::trackPopupMenu(HMENU menu, UINT flags, int x, int y, int r, HWND owner, const RECT* rc) {
    int configPos = -1, count = GetMenuItemCount(menu);
    bool hasOurs = false;
    for (int i = 0; i < count; ++i) {
        UINT id = GetMenuItemID(menu, i);
        if (id == kMenuConfigId) configPos = i;
        if (id == kMenuPerAppId) hasOurs = true;
    }
    if (configPos < 0 || owner != unikey_.window()) return g_origTrackPopupMenu(menu, flags, x, y, r, owner, rc);

    if (!hasOurs) {
        const wchar_t* label = vietGui() ? L"Bật/tắt theo ứng dụng..." : L"Per-app V/E rules...";
        InsertMenuW(menu, configPos, MF_BYPOSITION | MF_STRING, kMenuPerAppId, label);
    }
    UINT cmd = static_cast<UINT>(g_origTrackPopupMenu(menu, flags | TPM_RETURNCMD, x, y, r, owner, rc));
    if (cmd == kMenuPerAppId) {
        if (wnd_) PostMessageW(wnd_, kMsgShowUi, 0, 0);
        return (flags & TPM_RETURNCMD) ? 0 : TRUE;
    }
    if (flags & TPM_RETURNCMD) return cmd;
    if (cmd && !(flags & TPM_NONOTIFY)) PostMessageW(owner, WM_COMMAND, cmd, 0);
    return TRUE;
}

// ------------------------------------------------------------------ dialog ---

void Agent::showDialog() {
    if (!dlg_) {
        dlg_ = CreateDialogParamW(g_dll, MAKEINTRESOURCEW(IDD_SETTINGS), nullptr, DlgProc, 0);
        if (!dlg_) return;
    }
    ShowWindow(dlg_, SW_SHOWNORMAL);
    SetForegroundWindow(dlg_);
}

INT_PTR CALLBACK Agent::DlgProc(HWND d, UINT m, WPARAM w, LPARAM l) { return g_agent.onDialog(d, m, w, l); }

INT_PTR Agent::onDialog(HWND d, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
        case WM_INITDIALOG:
            dlgInit(d);
            return TRUE;
        case WM_TIMER:
            if (w == kTimerStatus && !finding_) dlgStatus(d);
            return TRUE;
        case WM_LBUTTONDOWN:
            return finderStart(d, POINT{GET_X_LPARAM(l), GET_Y_LPARAM(l)});
        case WM_MOUSEMOVE:
            if (finding_) finderTrack(d);
            return finding_;
        case WM_LBUTTONUP:
            if (finding_) finderEnd(d, true);
            return TRUE;
        case WM_CAPTURECHANGED:
            if (finding_) finderEnd(d, false);  // Esc, Alt+Tab, ...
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
                case IDC_ADD: dlgAdd(d); return TRUE;
                case IDC_REMOVE: dlgRemove(d); return TRUE;
                case IDCANCEL: DestroyWindow(d); return TRUE;
            }
            break;
        case WM_DESTROY:
            KillTimer(d, kTimerStatus);
            dlg_ = nullptr;
            return TRUE;
    }
    return FALSE;
}

void Agent::dlgInit(HWND d) {
    // UniKey's own tray icon group (V).
    HICON icon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(129));
    if (icon) {
        SendMessageW(d, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(icon));
        SendMessageW(d, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(icon));
    }

    HWND mode = GetDlgItem(d, IDC_MODE);
    for (const auto& m : kModes) SendMessageW(mode, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(m.label));
    SendMessageW(mode, CB_SETCURSEL, 1, 0);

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
    SendDlgItemMessageW(d, IDC_FINDER, STM_SETICON, reinterpret_cast<WPARAM>(LoadCursorW(nullptr, IDC_CROSS)), 0);
    dlgFillApps(d);
    dlgFillRules(d);
    dlgStatus(d);
    SetTimer(d, kTimerStatus, 1000, nullptr);
}

void Agent::dlgFillApps(HWND d) {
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

void Agent::dlgFillRules(HWND d) {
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

void Agent::dlgSelectRule(HWND d) {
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

void Agent::dlgAdd(HWND d) {
    wchar_t text[MAX_PATH + 1] = {};
    GetDlgItemTextW(d, IDC_APP, text, MAX_PATH);
    std::wstring exe = exeKey(text);
    if (exe.empty()) {
        dlgStatus(d, L"Hãy nhập hoặc chọn một ứng dụng.");
        SetFocus(GetDlgItem(d, IDC_APP));
        return;
    }
    int mode = static_cast<int>(SendDlgItemMessageW(d, IDC_MODE, CB_GETCURSEL, 0, 0));
    if (mode < 0) mode = 1;
    cfg_.rules[exe] = kModes[mode].rule;
    if (!cfg_.save()) MessageBoxW(d, (L"Không ghi được " + AppConfig::path()).c_str(), L"UniKey", MB_ICONERROR);
    current_.clear();  // re-apply when the user goes back to an app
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

void Agent::dlgRemove(HWND d) {
    HWND list = GetDlgItem(d, IDC_LIST);
    int sel = ListView_GetNextItem(list, -1, LVNI_SELECTED);
    if (sel < 0) {
        dlgStatus(d, L"Chọn một dòng trong danh sách để xóa.");
        return;
    }
    wchar_t exe[MAX_PATH] = {};
    ListView_GetItemText(list, sel, 0, exe, MAX_PATH);
    cfg_.rules.erase(exe);
    if (!cfg_.save()) MessageBoxW(d, (L"Không ghi được " + AppConfig::path()).c_str(), L"UniKey", MB_ICONERROR);
    current_.clear();
    dlgFillRules(d);
    dlgStatus(d, std::wstring(L"Đã xóa: ") + exe);
}

void Agent::dlgStatus(HWND d, const std::wstring& extra) {
    int st = ensureUniKey() ? unikey_.state() : -1;
    std::wstring s = st < 0   ? L"Không đọc được trạng thái UniKey (bản UniKey không hỗ trợ)"
                     : st     ? L"UniKey: đang gõ tiếng Việt (V)"
                              : L"UniKey: đang gõ tiếng Anh (E)";
    if (!extra.empty()) {
        statusExtra_ = extra;
        statusExtraAt_ = GetTickCount64();
    }
    if (!statusExtra_.empty() && GetTickCount64() - statusExtraAt_ < 4000) s = statusExtra_ + L"  ·  " + s;
    SetDlgItemTextW(d, IDC_STATUS, s.c_str());
}

// ---- finder: drag the crosshair onto any window to pick its .exe ----------
// (the static control has no SS_NOTIFY, so clicks on it reach the dialog)

std::wstring exeAtCursor() {
    POINT pt;
    GetCursorPos(&pt);
    HWND w = GetAncestor(WindowFromPoint(pt), GA_ROOT);
    DWORD pid = 0;
    if (w) GetWindowThreadProcessId(w, &pid);
    if (!pid || pid == GetCurrentProcessId()) return L"";
    return processExe(pid);
}

bool Agent::finderStart(HWND d, POINT clientPt) {
    RECT rc;
    GetWindowRect(GetDlgItem(d, IDC_FINDER), &rc);
    MapWindowPoints(nullptr, d, reinterpret_cast<POINT*>(&rc), 2);
    if (!PtInRect(&rc, clientPt)) return FALSE;
    finding_ = true;
    findingExe_.clear();
    SendDlgItemMessageW(d, IDC_FINDER, STM_SETICON, 0, 0);  // the crosshair "leaves" its box
    SetCapture(d);
    SetCursor(LoadCursorW(nullptr, IDC_CROSS));
    SetDlgItemTextW(d, IDC_STATUS, L"Kéo tới cửa sổ ứng dụng cần chọn rồi thả chuột...");
    return TRUE;
}

void Agent::finderTrack(HWND d) {
    std::wstring exe = exeAtCursor();
    if (exe == findingExe_) return;
    findingExe_ = exe;
    SetDlgItemTextW(d, IDC_STATUS, exe.empty() ? L"Kéo tới cửa sổ ứng dụng cần chọn rồi thả chuột..."
                                               : (L"Thả để chọn: " + exe).c_str());
}

void Agent::finderEnd(HWND d, bool accept) {
    finding_ = false;  // before ReleaseCapture: it sends WM_CAPTURECHANGED
    if (GetCapture() == d) ReleaseCapture();
    SendDlgItemMessageW(d, IDC_FINDER, STM_SETICON, reinterpret_cast<WPARAM>(LoadCursorW(nullptr, IDC_CROSS)), 0);
    std::wstring exe = accept ? exeAtCursor() : L"";
    if (exe.empty()) {
        dlgStatus(d, accept ? L"Không nhận ra ứng dụng ở chỗ vừa thả." : L"");
        return;
    }
    SetDlgItemTextW(d, IDC_APP, exe.c_str());
    dlgStatus(d, L"Đã chọn: " + exe + L" — chọn chế độ rồi bấm Thêm");
    SetFocus(GetDlgItem(d, IDC_MODE));
}

DWORD WINAPI AgentThread(void*) {
    // Shell/COM based controls expect an STA on the UI thread. (There is no
    // file-open dialog: it loads shell extensions into UniKey and crashed
    // in combase/urlmon — the finder crosshair replaces it.)
    HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);
    g_agent.run();
    if (SUCCEEDED(com)) CoUninitialize();
    return 0;
}

}  // namespace

void startAgent(HINSTANCE dll) {
    g_dll = dll;
    if (HANDLE t = CreateThread(nullptr, 0, AgentThread, nullptr, 0, nullptr)) CloseHandle(t);
}

}  // namespace uk
