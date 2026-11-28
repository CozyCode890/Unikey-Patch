// ukctl — command line control for UniKey 4.6 (x64).
//
// Designed to be called by editors, e.g. VSCodeVim:
//   "vim.autoSwitchInputMethod.obtainIMCmd": "C:\\...\\ukctl.exe get",
//   "vim.autoSwitchInputMethod.switchIMCmd": "C:\\...\\ukctl.exe set {im}",
//   "vim.autoSwitchInputMethod.defaultIM": "en"
#include <windows.h>
#include <shellapi.h>

#include <cstdio>
#include <string>
#include <vector>

#include "appconfig.h"
#include "ukbridge.h"
#include "version.h"

namespace {

enum Exit { kOk = 0, kUsage = 1, kNoUniKey = 2, kFailed = 3 };

void out(const std::wstring& s) {
    // UTF-8 output that works both on a console and through pipes.
    int n = WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
    std::string u(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), u.data(), n, nullptr, nullptr);
    fwrite(u.data(), 1, u.size(), stdout);
}
void outln(const std::wstring& s) { out(s + L"\n"); }
void err(const std::wstring& s) {
    fflush(stdout);
    int n = WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
    std::string u(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), u.data(), n, nullptr, nullptr);
    fprintf(stderr, "ukctl: %s\n", u.c_str());
}

void usage() {
    out(L"ukctl " UKPATCH_VERSION_W L" - control UniKey 4.6 from the command line\n"
        L"\n"
        L"Input mode:\n"
        L"  ukctl get                 print current mode: vn | en\n"
        L"  ukctl set <vn|en>         switch to Vietnamese / English (aliases: v e on off 1 0)\n"
        L"  ukctl toggle              switch V <-> E, print the new mode\n"
        L"  ukctl status              show UniKey process and mode\n"
        L"\n"
        L"Per-app rules (applied by ukapps.exe when an app gets focus):\n"
        L"  ukctl apps list\n"
        L"  ukctl apps add <exe> <vn|en|off>   e.g. ukctl apps add WindowsTerminal.exe en\n"
        L"  ukctl apps remove <exe>\n"
        L"  ukctl apps ui                      open the ukapps settings window\n"
        L"  (vn/en: switch when the app gets focus; off: keep English in that app)\n"
        L"\n"
        L"Exit codes: 0 ok, 1 usage, 2 UniKey not running/unsupported, 3 failed.\n");
}

int connectOr(uk::Bridge& b) {
    if (b.connect()) return kOk;
    err(b.lastError());
    return kNoUniKey;
}

HWND daemonWindow() { return FindWindowW(uk::kDaemonClass, nullptr); }

void notifyDaemon() {
    if (HWND h = daemonWindow()) {
        PostMessageW(h, uk::kMsgReload, 0, 0);
    } else {
        err(L"note: ukapps.exe is not running, rules take effect once it starts");
    }
}

int cmdApps(const std::vector<std::wstring>& a) {
    uk::AppConfig cfg;
    cfg.load();
    const std::wstring sub = a.size() > 1 ? a[1] : L"list";

    if (sub == L"list" || sub == L"ls") {
        outln(L"config: " + uk::AppConfig::path());
        if (cfg.rules.empty()) outln(L"(no app rules)");
        for (const auto& [exe, rule] : cfg.rules) outln(L"  " + exe + L" = " + uk::ruleName(rule));
        outln(std::wstring(L"ukapps daemon: ") + (daemonWindow() ? L"running" : L"not running"));
        return kOk;
    }
    if (sub == L"add" || sub == L"set") {
        uk::AppRule rule;
        if (a.size() != 4 || !uk::parseRule(a[3], &rule)) {
            err(L"usage: ukctl apps add <exe> <vn|en|off>");
            return kUsage;
        }
        std::wstring key = uk::exeKey(a[2]);
        cfg.rules[key] = rule;
        if (!cfg.save()) { err(L"cannot write " + uk::AppConfig::path()); return kFailed; }
        outln(key + L" = " + uk::ruleName(rule));
        notifyDaemon();
        return kOk;
    }
    if (sub == L"remove" || sub == L"rm" || sub == L"del") {
        if (a.size() != 3) { err(L"usage: ukctl apps remove <exe>"); return kUsage; }
        std::wstring key = uk::exeKey(a[2]);
        if (!cfg.rules.erase(key)) { err(key + L" has no rule"); return kFailed; }
        if (!cfg.save()) { err(L"cannot write " + uk::AppConfig::path()); return kFailed; }
        outln(L"removed " + key);
        notifyDaemon();
        return kOk;
    }
    if (sub == L"ui" || sub == L"open") {
        if (HWND h = daemonWindow()) {
            DWORD pid = 0;
            GetWindowThreadProcessId(h, &pid);
            AllowSetForegroundWindow(pid);
            PostMessageW(h, uk::kMsgShowUi, 0, 0);
            return kOk;
        }
        std::wstring exe = uk::moduleDir() + L"\\ukapps.exe";
        if (reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", exe.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) <= 32) {
            err(L"cannot start " + exe);
            return kFailed;
        }
        return kOk;
    }
    err(L"unknown apps command: " + sub);
    return kUsage;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    std::vector<std::wstring> a(argv + 1, argv + argc);
    if (a.empty() || a[0] == L"help" || a[0] == L"-h" || a[0] == L"--help" || a[0] == L"/?") {
        usage();
        return a.empty() ? kUsage : kOk;
    }
    if (a[0] == L"--version" || a[0] == L"version") {
        outln(L"ukctl " UKPATCH_VERSION_W);
        return kOk;
    }
    if (a[0] == L"apps") return cmdApps(a);

    uk::Bridge b;
    if (a[0] == L"get") {
        if (int rc = connectOr(b)) return rc;
        int s = b.getState();
        if (s < 0) { err(b.lastError()); return kFailed; }
        outln(uk::modeName(s));
        return kOk;
    }
    if (a[0] == L"set") {
        int want = a.size() == 2 ? uk::parseMode(a[1]) : -1;
        if (want < 0) { err(L"usage: ukctl set <vn|en>"); return kUsage; }
        if (int rc = connectOr(b)) return rc;
        if (!b.setState(want ? uk::InputMode::Vietnamese : uk::InputMode::English)) {
            err(b.lastError());
            return kFailed;
        }
        return kOk;
    }
    if (a[0] == L"toggle") {
        if (int rc = connectOr(b)) return rc;
        if (!b.toggle()) { err(b.lastError()); return kFailed; }
        outln(uk::modeName(b.getState()));
        return kOk;
    }
    if (a[0] == L"status") {
        if (int rc = connectOr(b)) return rc;
        wchar_t buf[128];
        outln(L"UniKey:  " + b.exePath());
        swprintf(buf, 128, L"pid:     %lu", b.pid());
        outln(buf);
        swprintf(buf, 128, L"window:  0x%llX (tray msg 0x%X)",
                 static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(b.window())), b.iconMessage());
        outln(buf);
        outln(std::wstring(L"mode:    ") + uk::modeName(b.getState()));
        return kOk;
    }
    err(L"unknown command: " + a[0] + L" (try: ukctl help)");
    return kUsage;
}
