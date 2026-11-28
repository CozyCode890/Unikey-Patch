#include "appconfig.h"

#include <cwctype>
#include <vector>

namespace uk {
namespace {

std::wstring lower(std::wstring s) {
    for (auto& c : s) c = static_cast<wchar_t>(towlower(c));
    return s;
}

std::wstring trim(const std::wstring& s) {
    size_t a = s.find_first_not_of(L" \t\r\n\"");
    if (a == std::wstring::npos) return L"";
    size_t b = s.find_last_not_of(L" \t\r\n\"");
    return s.substr(a, b - a + 1);
}

}  // namespace

const wchar_t* ruleName(AppRule r) {
    switch (r) {
        case AppRule::Vietnamese: return L"vn";
        case AppRule::English: return L"en";
        case AppRule::Exclude: return L"off";
    }
    return L"?";
}

bool parseRule(const std::wstring& in, AppRule* out) {
    std::wstring s = lower(trim(in));
    if (s == L"vn" || s == L"vi" || s == L"v") { *out = AppRule::Vietnamese; return true; }
    if (s == L"en" || s == L"e") { *out = AppRule::English; return true; }
    if (s == L"off" || s == L"exclude" || s == L"x") { *out = AppRule::Exclude; return true; }
    return false;
}

int parseMode(const std::wstring& in) {
    std::wstring s = lower(trim(in));
    if (s == L"vn" || s == L"vi" || s == L"v" || s == L"on" || s == L"1" || s == L"viet" || s == L"vietnamese") return 1;
    if (s == L"en" || s == L"e" || s == L"off" || s == L"0" || s == L"eng" || s == L"english") return 0;
    return -1;
}

const wchar_t* modeName(int state) { return state == 1 ? L"vn" : state == 0 ? L"en" : L"?"; }

std::wstring exeKey(const std::wstring& pathOrName) {
    std::wstring s = trim(pathOrName);
    size_t slash = s.find_last_of(L"\\/");
    if (slash != std::wstring::npos) s = s.substr(slash + 1);
    s = lower(s);
    if (!s.empty() && s.find(L'.') == std::wstring::npos) s += L".exe";
    return s;
}

std::wstring exeDir() {
    std::vector<wchar_t> buf(MAX_PATH);
    for (;;) {
        DWORD n = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
        if (n == 0) return L".";
        if (n < buf.size()) break;
        buf.resize(buf.size() * 2);
    }
    std::wstring p(buf.data());
    size_t slash = p.find_last_of(L"\\/");
    return slash == std::wstring::npos ? L"." : p.substr(0, slash);
}

std::wstring AppConfig::path() { return exeDir() + L"\\ukpatch.ini"; }

bool AppConfig::load() {
    const std::wstring file = path();
    rules.clear();
    std::vector<wchar_t> buf(32 * 1024);
    DWORD n = GetPrivateProfileSectionW(L"Apps", buf.data(), static_cast<DWORD>(buf.size()), file.c_str());
    for (const wchar_t* p = buf.data(); p < buf.data() + n && *p; p += wcslen(p) + 1) {
        std::wstring line(p);
        if (line[0] == L';' || line[0] == L'#') continue;
        size_t eq = line.find(L'=');
        if (eq == std::wstring::npos) continue;
        AppRule r;
        std::wstring key = exeKey(line.substr(0, eq));
        if (!key.empty() && parseRule(line.substr(eq + 1), &r)) rules[key] = r;
    }
    return GetFileAttributesW(file.c_str()) != INVALID_FILE_ATTRIBUTES;
}

bool AppConfig::save() const {
    const std::wstring file = path();
    // Rewrite the whole [Apps] section (double-NUL terminated "k=v\0" list).
    std::wstring section;
    for (const auto& [exe, rule] : rules) {
        section += exe + L"=" + ruleName(rule);
        section.push_back(L'\0');
    }
    section.push_back(L'\0');
    bool ok = WritePrivateProfileSectionW(L"Apps", section.c_str(), file.c_str());
    WritePrivateProfileStringW(nullptr, nullptr, nullptr, file.c_str());  // flush cache
    return ok;
}

}  // namespace uk
