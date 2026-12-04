// Command line of the patched UniKey:
//   UniKeyNT.exe --get | --set <vn|en> | --toggle | --status
//   UniKeyNT.exe --apps [list | add <exe> <vn|en|off> | remove <exe> | ui]
//   UniKeyNT.exe --help | --version
// Talks to the agent window inside the running UniKey instance.
#include "cli.h"

#include <windows.h>
#include <shellapi.h>

#include <cstdio>
#include <string>
#include <vector>

#include "appconfig.h"
#include "version.h"

namespace uk {
namespace {

enum Exit { kOk = 0, kUsage = 1, kNoUniKey = 2, kFailed = 3 };

const wchar_t* const kCommands[] = {L"--get", L"--set", L"--toggle", L"--status", L"--apps", L"--help", L"--version"};

HANDLE g_out = nullptr;
HANDLE g_err = nullptr;

// UniKeyNT.exe is a GUI program: use inherited pipes when present (editors,
// scripts), otherwise attach to the parent console so output is visible.
void initOutput() {
    g_out = GetStdHandle(STD_OUTPUT_HANDLE);
    g_err = GetStdHandle(STD_ERROR_HANDLE);
    if ((!g_out || g_out == INVALID_HANDLE_VALUE) && AttachConsole(ATTACH_PARENT_PROCESS)) {
        g_out = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (!g_err || g_err == INVALID_HANDLE_VALUE) g_err = g_out;
    }
    if (!g_err || g_err == INVALID_HANDLE_VALUE) g_err = g_out;
}

void write(HANDLE h, const std::wstring& s) {
    if (!h || h == INVALID_HANDLE_VALUE) return;
    DWORD mode, n;
    if (GetConsoleMode(h, &mode)) {
        WriteConsoleW(h, s.c_str(), static_cast<DWORD>(s.size()), &n, nullptr);
        return;
    }
    int len = WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
    std::string u(len, '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), u.data(), len, nullptr, nullptr);
    WriteFile(h, u.data(), static_cast<DWORD>(u.size()), &n, nullptr);
}
void outln(const std::wstring& s) { write(g_out, s + L"\n"); }
void err(const std::wstring& s) { write(g_err, L"UniKey: " + s + L"\n"); }

void usage() {
    write(g_out,
          UNIKEY_BASE_W L"\n"
          L"Unikey-Patch " UKPATCH_VERSION_W L" (ukpatch.dll)\n"
          L"\n"
          L"  UniKeyNT.exe --get                print current mode: vn | en\n"
          L"  UniKeyNT.exe --set <vn|en>        switch to Vietnamese / English (aliases: v e on off 1 0)\n"
          L"  UniKeyNT.exe --toggle             switch V <-> E, print the new mode\n"
          L"  UniKeyNT.exe --status             show the running UniKey and its mode\n"
          L"  UniKeyNT.exe --apps list\n"
          L"  UniKeyNT.exe --apps add <exe> <vn|en|off>\n"
          L"  UniKeyNT.exe --apps remove <exe>\n"
          L"  UniKeyNT.exe --apps ui            open the per-app rules window\n"
          L"\n"
          L"Per-app rules: vn/en switch when the app gets focus, off keeps English in it.\n"
          L"Exit codes: 0 ok, 1 usage, 2 UniKey not running, 3 failed.\n");
}

HWND agent() { return FindWindowW(kAgentClass, nullptr); }

int send(UINT msg, WPARAM w = 0) {
    HWND a = agent();
    if (!a) {
        err(L"UniKey is not running (start UniKeyNT.exe first)");
        return -2;
    }
    DWORD_PTR res = static_cast<DWORD_PTR>(-1);
    if (!SendMessageTimeoutW(a, msg, w, 0, SMTO_ABORTIFHUNG | SMTO_BLOCK, 3000, &res)) {
        err(L"UniKey did not answer");
        return -1;
    }
    return static_cast<int>(static_cast<LONG_PTR>(res));
}

int stateResult(int s) {
    if (s == -2) return kNoUniKey;
    if (s < 0) {
        if (s == -1) err(L"cannot read/switch the input mode (unsupported UniKey build?)");
        return kFailed;
    }
    outln(modeName(s));
    return kOk;
}

int cmdApps(const std::vector<std::wstring>& a) {
    AppConfig cfg;
    cfg.load();
    const std::wstring sub = a.size() > 1 ? a[1] : L"list";
    auto notify = [] {
        if (HWND h = agent()) PostMessageW(h, kMsgReload, 0, 0);
    };
    if (sub == L"list" || sub == L"ls") {
        outln(L"config: " + AppConfig::path());
        if (cfg.rules.empty()) outln(L"(no app rules)");
        for (const auto& [exe, rule] : cfg.rules) outln(L"  " + exe + L" = " + ruleName(rule));
        return kOk;
    }
    if (sub == L"add" || sub == L"set") {
        AppRule rule;
        if (a.size() != 4 || !parseRule(a[3], &rule)) {
            err(L"usage: UniKeyNT.exe --apps add <exe> <vn|en|off>");
            return kUsage;
        }
        std::wstring key = exeKey(a[2]);
        cfg.rules[key] = rule;
        if (!cfg.save()) { err(L"cannot write " + AppConfig::path()); return kFailed; }
        outln(key + L" = " + ruleName(rule));
        notify();
        return kOk;
    }
    if (sub == L"remove" || sub == L"rm" || sub == L"del") {
        if (a.size() != 3) { err(L"usage: UniKeyNT.exe --apps remove <exe>"); return kUsage; }
        std::wstring key = exeKey(a[2]);
        if (!cfg.rules.erase(key)) { err(key + L" has no rule"); return kFailed; }
        if (!cfg.save()) { err(L"cannot write " + AppConfig::path()); return kFailed; }
        outln(L"removed " + key);
        notify();
        return kOk;
    }
    if (sub == L"ui" || sub == L"open") {
        HWND h = agent();
        if (!h) { err(L"UniKey is not running (start UniKeyNT.exe first)"); return kNoUniKey; }
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        AllowSetForegroundWindow(pid);
        PostMessageW(h, kMsgShowUi, 0, 0);
        return kOk;
    }
    err(L"unknown --apps command: " + sub);
    return kUsage;
}

int run() {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::wstring> a;
    for (int i = 1; i < argc; ++i) a.emplace_back(argv[i]);
    LocalFree(argv);
    if (a.empty()) return kUsage;
    a[0] = a[0].substr(2);  // drop "--"

    if (a[0] == L"help") { usage(); return kOk; }
    if (a[0] == L"version") {
        outln(L"Unikey-Patch " UKPATCH_VERSION_W);
        outln(UNIKEY_BASE_W);
        return kOk;
    }
    if (a[0] == L"apps") return cmdApps(a);
    if (a[0] == L"get") return stateResult(send(kMsgGet));
    if (a[0] == L"toggle") return stateResult(send(kMsgToggle));
    if (a[0] == L"set") {
        int want = a.size() == 2 ? parseMode(a[1]) : -1;
        if (want < 0) { err(L"usage: UniKeyNT.exe --set <vn|en>"); return kUsage; }
        int s = send(kMsgSet, want);
        return s < 0 ? stateResult(s) : kOk;
    }
    if (a[0] == L"status") {
        HWND h = agent();
        if (!h) { err(L"UniKey is not running"); return kNoUniKey; }
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        outln(L"UniKey pid: " + std::to_wstring(pid));
        outln(L"config:     " + AppConfig::path());
        outln(std::wstring(L"mode:       ") + modeName(send(kMsgGet)));
        return kOk;
    }
    return kUsage;
}

}  // namespace

bool isCliCommandLine() {
    // Skip the program name (quoted or not), then compare the first argument.
    const wchar_t* p = GetCommandLineW();
    if (*p == L'"') {
        for (++p; *p && *p != L'"'; ++p) {}
        if (*p) ++p;
    } else {
        while (*p && *p != L' ' && *p != L'\t') ++p;
    }
    while (*p == L' ' || *p == L'\t') ++p;
    for (const wchar_t* cmd : kCommands) {
        size_t n = lstrlenW(cmd);
        if (CompareStringOrdinal(p, static_cast<int>(n), cmd, static_cast<int>(n), TRUE) == CSTR_EQUAL &&
            (p[n] == 0 || p[n] == L' ' || p[n] == L'\t'))
            return true;
    }
    return false;
}

void cliEntry() {
    initOutput();
    UINT code = static_cast<UINT>(run());
    ExitProcess(code);
}

}  // namespace uk
