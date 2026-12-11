#include "updater.h"
#include <winhttp.h>
#include <bcrypt.h>
#include <algorithm>
#include <cwchar>
#include <vector>

namespace up {

static std::wstring Wide(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}
static std::wstring Lower(std::wstring s) { for (auto& c : s) c = (wchar_t)towlower(c); return s; }

static std::vector<int> Parts(std::wstring v) {
    if (!v.empty() && (v[0] == L'v' || v[0] == L'V')) v.erase(0, 1);
    std::vector<int> p;
    size_t i = 0;
    while (i < v.size() && p.size() < 4) {
        if (!iswdigit(v[i])) break;
        int n = 0;
        while (i < v.size() && iswdigit(v[i])) { n = n * 10 + (v[i] - L'0'); if (n > 100000) n = 100000; ++i; }
        p.push_back(n);
        if (i < v.size() && v[i] == L'.') ++i; else break;
    }
    while (p.size() < 3) p.push_back(0);
    return p;
}
bool Newer(const std::wstring& a, const std::wstring& b) {
    auto x = Parts(a), y = Parts(b);
    x.resize(4); y.resize(4);
    return x > y;
}

// value of the first "key": "..." at or after `from`; no escape handling is needed for versions and URLs
static bool JsonString(const std::string& j, const std::string& key, size_t& from, std::string& out) {
    std::string pat = "\"" + key + "\"";
    size_t at = j.find(pat, from);
    if (at == std::string::npos) return false;
    size_t colon = j.find(':', at + pat.size());
    if (colon == std::string::npos) return false;
    size_t q1 = j.find_first_not_of(" \t\r\n", colon + 1);
    if (q1 == std::string::npos || j[q1] != '"') return false;
    size_t q2 = j.find('"', q1 + 1);
    if (q2 == std::string::npos) return false;
    out = j.substr(q1 + 1, q2 - q1 - 1);
    from = q2 + 1;
    return true;
}

static bool EndsWith(const std::wstring& s, const std::wstring& tail) {
    return s.size() >= tail.size() && Lower(s.substr(s.size() - tail.size())) == Lower(tail);
}

bool ParseRelease(const std::string& json, const std::wstring& repo, Info& out) {
    out = Info();
    size_t at = 0;
    std::string tag;
    if (!JsonString(json, "tag_name", at, tag) || tag.empty() || tag.size() > 40) return false;
    out.version = Wide(tag);
    if (!out.version.empty() && (out.version[0] == L'v' || out.version[0] == L'V')) out.version.erase(0, 1);
    std::wstring prefix = L"https://github.com/" + repo + L"/releases/download/";
    std::wstring local = Lower(prefix);
    at = 0;
    std::string url;
    while (JsonString(json, "browser_download_url", at, url)) {
        std::wstring w = Wide(url);
        bool own = Lower(w).compare(0, local.size(), local) == 0;
        // loopback is accepted only so the updater can be tested against a local server
        bool test = w.compare(0, 17, L"http://127.0.0.1:") == 0;
        if (!own && !test) continue;
        if (EndsWith(w, L"/FileOrganizer-Setup.exe")) out.exeUrl = w;
        else if (EndsWith(w, L"/FileOrganizer-Setup.exe.sha256")) out.hashUrl = w;
    }
    out.ok = true;
    return true;
}

std::string Sha256Hex(const std::string& data) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE h = nullptr;
    UCHAR digest[32] = {};
    std::string hex;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0) return "";
    if (BCryptCreateHash(alg, &h, nullptr, 0, nullptr, 0, 0) >= 0) {
        size_t at = 0;
        bool ok = true;
        while (ok && at < data.size()) {
            ULONG n = (ULONG)std::min<size_t>(data.size() - at, 1 << 24);
            ok = BCryptHashData(h, (PUCHAR)data.data() + at, n, 0) >= 0;
            at += n;
        }
        if (ok && BCryptFinishHash(h, digest, 32, 0) >= 0) {
            static const char* d = "0123456789abcdef";
            for (UCHAR b : digest) { hex += d[b >> 4]; hex += d[b & 15]; }
        }
        BCryptDestroyHash(h);
    }
    BCryptCloseAlgorithmProvider(alg, 0);
    return hex;
}

// ------------------------------------------------------------------ HTTP

static bool Get(const std::wstring& url, size_t maxBytes, const std::wstring& agent, std::string& body, std::wstring& error) {
    body.clear();
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof uc;
    wchar_t host[256], path[2048];
    uc.lpszHostName = host; uc.dwHostNameLength = 256;
    uc.lpszUrlPath = path; uc.dwUrlPathLength = 2048;
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &uc)) { error = L"Bad update address"; return false; }
    bool secure = uc.nScheme == INTERNET_SCHEME_HTTPS;
    if (!secure && url.compare(0, 17, L"http://127.0.0.1:") != 0) { error = L"Updates must use HTTPS"; return false; }
    HINTERNET s = WinHttpOpen(agent.c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0);
    if (!s) { error = L"Network is not available"; return false; }
    WinHttpSetTimeouts(s, 10000, 10000, 20000, 30000);
    DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | 0x00002000 /*TLS 1.3*/;
    WinHttpSetOption(s, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof protocols);
    bool ok = false;
    HINTERNET c = WinHttpConnect(s, host, uc.nPort, 0);
    HINTERNET r = c ? WinHttpOpenRequest(c, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, secure ? WINHTTP_FLAG_SECURE : 0) : nullptr;
    if (r && WinHttpSendRequest(r, L"Accept: application/vnd.github+json\r\n", (DWORD)-1, nullptr, 0, 0, 0) && WinHttpReceiveResponse(r, nullptr)) {
        DWORD status = 0, size = sizeof status;
        WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &size, nullptr);
        if (status == 200) {
            ok = true;
            for (;;) {
                DWORD avail = 0;
                if (!WinHttpQueryDataAvailable(r, &avail)) { ok = false; break; }
                if (!avail) break;
                if (body.size() + avail > maxBytes) { ok = false; error = L"The update file is unexpectedly large"; break; }
                size_t old = body.size();
                body.resize(old + avail);
                DWORD got = 0;
                if (!WinHttpReadData(r, &body[old], avail, &got)) { ok = false; break; }
                body.resize(old + got);
            }
            if (!ok && error.empty()) error = L"The connection was interrupted";
        } else if (status == 404) error = L"No release was found";
        else if (status == 403 || status == 429) error = L"GitHub is limiting requests right now. Try again later.";
        else error = L"The server answered with error " + std::to_wstring(status);
    } else error = L"Could not reach the update server";
    if (r) WinHttpCloseHandle(r);
    if (c) WinHttpCloseHandle(c);
    WinHttpCloseHandle(s);
    return ok;
}

static std::wstring Agent() { return L"FileOrganizer-Updater"; }

Info Check(const std::wstring& repo, const std::wstring& current) {
    Info info;
    if (repo.empty()) { info.error = L"Updates are not set up in this build."; return info; }
    wchar_t over[300] = L"";
    DWORD n = GetEnvironmentVariableW(L"FILEORG_UPDATE_API", over, 300);   // loopback only, see Get()
    std::wstring api = (n && n < 300) ? over : L"https://api.github.com/repos/" + repo + L"/releases/latest";
    std::string body;
    if (!Get(api, 1 << 20, Agent(), body, info.error)) return info;
    if (!ParseRelease(body, repo, info)) { info = Info(); info.error = L"Unexpected answer from the update server"; return info; }
    info.newer = Newer(info.version, current);
    if (info.newer && (info.exeUrl.empty() || info.hashUrl.empty())) {
        info.ok = false;
        info.newer = false;
        info.error = L"The new release has no installer or checksum attached yet";
    }
    return info;
}

bool Download(const Info& info, const std::wstring& repo, const std::wstring& dir, std::wstring& path, std::wstring& error) {
    (void)repo;
    std::string hashText, exe;
    if (!Get(info.hashUrl, 4096, Agent(), hashText, error)) return false;
    std::string want;
    for (char c : hashText) {
        if (isxdigit((unsigned char)c)) want += (char)tolower(c); else break;
    }
    if (want.size() != 64) { error = L"The published checksum is malformed"; return false; }
    if (!Get(info.exeUrl, 64u << 20, Agent(), exe, error)) return false;
    if (exe.size() < 4096 || exe[0] != 'M' || exe[1] != 'Z') { error = L"The downloaded file is not a Windows program"; return false; }
    if (Sha256Hex(exe) != want) { error = L"The download is corrupted (checksum mismatch). Nothing was installed."; return false; }
    CreateDirectoryW(dir.c_str(), nullptr);
    path = dir + L"\\FileOrganizer-Setup-" + info.version + L"-" + std::to_wstring(GetCurrentProcessId()) + L".exe";
    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) { error = L"Could not save the update"; return false; }
    DWORD done = 0;
    bool ok = WriteFile(f, exe.data(), (DWORD)exe.size(), &done, nullptr) && done == exe.size();
    CloseHandle(f);
    if (!ok) { DeleteFileW(path.c_str()); error = L"Could not save the update (disk full?)"; return false; }
    return true;
}

}
