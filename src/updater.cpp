#ifndef UNICODE
#define UNICODE
#endif
#include "updater.hpp"

#include <windows.h>
#include <bcrypt.h>
#include <winhttp.h>

#include <array>
#include <cctype>
#include <cstdio>
#include <map>
#include <sstream>
#include <vector>

namespace updater {
namespace {

constexpr size_t MAX_EXE = 64u << 20;

struct Handle {
    HINTERNET h;
    Handle(HINTERNET x) : h(x) {}
    ~Handle() { if (h) WinHttpCloseHandle(h); }
    Handle(const Handle&) = delete;
    operator HINTERNET() const { return h; }
};

std::wstring widen(const std::string& s) { return std::wstring(s.begin(), s.end()); }

bool get(const std::string& url, std::string& body, size_t limit) {
    std::wstring u = widen(url);
    wchar_t host[256], path[2048];
    URL_COMPONENTS c{};
    c.dwStructSize = sizeof c;
    c.lpszHostName = host; c.dwHostNameLength = 256;
    c.lpszUrlPath = path; c.dwUrlPathLength = 2048;
    if (!WinHttpCrackUrl(u.c_str(), 0, 0, &c)) return false;
    bool https = c.nScheme == INTERNET_SCHEME_HTTPS;
#ifndef UPDATE_ALLOW_HTTP  // 로컬 테스트 빌드에서만 정의한다
    if (!https) return false;
#endif
    Handle s = WinHttpOpen(L"Namuville", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, nullptr, nullptr, 0);
    if (!s) return false;
    WinHttpSetTimeouts(s, 10000, 10000, 15000, 30000);
    Handle conn = WinHttpConnect(s, host, c.nPort, 0);
    if (!conn) return false;
    // 리다이렉트는 따라가되 https -> http 강등은 WinHTTP 기본 정책이 막는다.
    Handle r = WinHttpOpenRequest(conn, L"GET", path, nullptr, nullptr, nullptr, https ? WINHTTP_FLAG_SECURE : 0);
    if (!r || !WinHttpSendRequest(r, L"Cache-Control: no-cache\r\n", DWORD(-1), nullptr, 0, 0, 0) || !WinHttpReceiveResponse(r, nullptr)) return false;
    DWORD status = 0, n = sizeof status;
    if (!WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &n, nullptr) || status != 200) return false;
    body.clear();
    std::vector<char> buf(64 << 10);
    for (;;) {
        DWORD got = 0;
        if (!WinHttpReadData(r, buf.data(), DWORD(buf.size()), &got)) return false;
        if (!got) return true;
        if (body.size() + got > limit) return false;
        body.append(buf.data(), got);
    }
}

std::string sha256(const std::string& d) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE h = nullptr;
    std::array<unsigned char, 32> out{};
    bool ok = BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) >= 0 &&
              BCryptCreateHash(alg, &h, nullptr, 0, nullptr, 0, 0) >= 0 &&
              BCryptHashData(h, PUCHAR(d.data()), ULONG(d.size()), 0) >= 0 &&
              BCryptFinishHash(h, out.data(), ULONG(out.size()), 0) >= 0;
    if (h) BCryptDestroyHash(h);
    if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    if (!ok) return {};
    std::string hex;
    char t[3];
    for (auto b : out) { std::snprintf(t, 3, "%02x", b); hex += t; }
    return hex;
}

std::wstring exePath() {
    std::wstring p(32768, 0);
    p.resize(GetModuleFileNameW(nullptr, &p[0], DWORD(p.size())));
    return p;
}

bool writeFile(const std::wstring& path, const std::string& d) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD n = 0;
    bool ok = WriteFile(f, d.data(), DWORD(d.size()), &n, nullptr) && n == d.size() && FlushFileBuffers(f);
    CloseHandle(f);
    if (!ok) DeleteFileW(path.c_str());
    return ok;
}

bool parse(const std::string& v, std::array<int, 3>& out) {
    char tail;
    return std::sscanf(v.c_str(), "%d.%d.%d%c", &out[0], &out[1], &out[2], &tail) == 3;
}

std::wstring g_target;  // 교체를 마친 exe 경로 (실행 중 파일명이 바뀌므로 저장)

}  // namespace

bool newer(const std::string& a, const std::string& b) {
    std::array<int, 3> x{}, y{};
    return parse(a, x) && parse(b, y) && x > y;
}

Outcome checkAndInstall() {
    const std::string base = UPDATE_BASE_URL;
    if (base.empty()) return {Result::Disabled, {}};
    std::string text;
    if (!get(base + "/latest.txt", text, 4096)) return {Result::NetworkError, {}};
    std::map<std::string, std::string> kv;
    std::istringstream in(text);
    for (std::string line; std::getline(in, line);) {
        while (!line.empty() && std::isspace(static_cast<unsigned char>(line.back()))) line.pop_back();
        size_t eq = line.find('=');
        if (eq != std::string::npos) kv[line.substr(0, eq)] = line.substr(eq + 1);
    }
    std::array<int, 3> v{};
    if (!parse(kv["version"], v) || kv["sha256"].size() != 64) return {Result::BadManifest, {}};
    if (!newer(kv["version"], APP_VERSION)) return {Result::UpToDate, APP_VERSION};

    std::string exe;
    if (!get(base + "/Namuville.exe", exe, MAX_EXE)) return {Result::NetworkError, {}};
    if (sha256(exe) != kv["sha256"] || exe.compare(0, 2, "MZ") != 0) return {Result::HashMismatch, {}};

    // 실행 중인 exe는 덮어쓸 수 없지만 이름 변경은 가능하다.
    std::wstring self = exePath(), fresh = self + L".new", old = self + L".old";
    if (!writeFile(fresh, exe)) return {Result::WriteError, {}};
    DeleteFileW(old.c_str());
    if (!MoveFileExW(self.c_str(), old.c_str(), MOVEFILE_REPLACE_EXISTING)) { DeleteFileW(fresh.c_str()); return {Result::WriteError, {}}; }
    if (!MoveFileExW(fresh.c_str(), self.c_str(), 0)) {
        MoveFileExW(old.c_str(), self.c_str(), 0);
        DeleteFileW(fresh.c_str());
        return {Result::WriteError, {}};
    }
    g_target = self;
    return {Result::Installed, kv["version"]};
}

bool restart() {
    if (g_target.empty()) return false;
    std::wstring cmd = L"\"" + g_target + L"\" --updated";
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(g_target.c_str(), &cmd[0], nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return true;
    }
    MoveFileExW((g_target + L".old").c_str(), g_target.c_str(), MOVEFILE_REPLACE_EXISTING);
    return false;
}

void cleanupOld() { DeleteFileW((exePath() + L".old").c_str()); }

}  // namespace updater
