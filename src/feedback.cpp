#include "feedback.h"
#include <algorithm>
#include <functional>
#include <map>

namespace fb {

static const wchar_t* kNames[TypeCount] = { L"Bug", L"Suggestion", L"Question", L"Feedback" };
const wchar_t* TypeName(int t) { return kNames[(t >= 0 && t < TypeCount) ? t : Other]; }

std::string Utf8(const std::wstring& s) {
    if (s.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0, nullptr, nullptr);
    std::string out(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), &out[0], n, nullptr, nullptr);
    return out;
}

std::wstring UrlEncode(const std::wstring& s) {
    static const char* hex = "0123456789ABCDEF";
    std::wstring out;
    for (unsigned char c : Utf8(s)) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') out += (wchar_t)c;
        else { out += L'%'; out += (wchar_t)hex[c >> 4]; out += (wchar_t)hex[c & 15]; }
    }
    return out;
}

std::wstring Clean(const std::wstring& in) {
    std::wstring out;
    for (size_t i = 0; i < in.size(); ++i) {
        wchar_t c = in[i];
        if (c == L'\r') { if (i + 1 < in.size() && in[i + 1] == L'\n') continue; c = L'\n'; }
        if (c < 32 && c != L'\n' && c != L'\t') continue;
        if (c == 0x7f) continue;
        out += c;
    }
    size_t a = out.find_first_not_of(L" \t\n"), b = out.find_last_not_of(L" \t\n");
    return a == std::wstring::npos ? L"" : out.substr(a, b - a + 1);
}

// cut at `max` UTF-16 units without splitting a surrogate pair
static std::wstring Cut(const std::wstring& s, size_t max) {
    if (s.size() <= max) return s;
    size_t n = max;
    if (n > 0 && s[n - 1] >= 0xD800 && s[n - 1] <= 0xDBFF) --n;
    return s.substr(0, n);
}

std::wstring Title(int type, const std::wstring& message) {
    std::wstring m = Clean(message), line;
    size_t end = m.find(L'\n');
    line = m.substr(0, end);
    std::replace(line.begin(), line.end(), L'\t', L' ');
    size_t a = line.find_first_not_of(L' ');
    line = a == std::wstring::npos ? L"" : line.substr(a);
    if (line.empty()) line = L"(no title)";
    if (line.size() > 70) {
        line = Cut(line, 70);
        size_t sp = line.find_last_of(L' ');
        if (sp != std::wstring::npos && sp > 40) line.resize(sp);
        line += L"\x2026";
    }
    return std::wstring(L"[") + TypeName(type) + L"] " + line;
}

std::wstring Diagnostics(const Env& e) {
    std::wstring d;
    d += L"- App version: " + e.version + L"\n";
    d += L"- Windows: " + e.windows + L"\n";
    d += std::wstring(L"- Theme: ") + (e.dark ? L"dark" : L"light") + L"\n";
    d += std::wstring(L"- Month folders: ") + (e.byMonth ? L"on" : L"off") + L", move shortcuts: " + (e.shortcuts ? L"on" : L"off") + L"\n";
    if (e.moved >= 0)
        d += L"- Last run: " + std::to_wstring(e.moved) + L" moved, " + std::to_wstring(e.skipped) + L" skipped, " + std::to_wstring(e.failed) + L" failed\n";
    else d += L"- Last run: none in this session\n";
    std::map<std::wstring, int> counts;
    for (const auto& p : e.problems) ++counts[p];
    int shown = 0;
    for (const auto& c : counts) {
        if (++shown > 5) break;
        d += L"- Problem: " + c.first + (c.second > 1 ? L" (x" + std::to_wstring(c.second) + L")" : L"") + L"\n";
    }
    return d;
}

std::wstring Body(const std::wstring& message, const std::wstring& diag, bool shortened) {
    std::wstring b = Clean(message);
    if (shortened) b += L"\n\n_(The message was shortened to fit. The full text is on your clipboard: press Ctrl+V to replace this box.)_";
    if (!diag.empty()) b += L"\n\n---\n<details><summary>Technical details (sent from the app)</summary>\n\n" + diag + L"\n</details>\n";
    return b;
}

std::wstring FullReport(int type, const std::wstring& message, const std::wstring& diag) {
    std::wstring m = Clean(message);
    std::wstring out = Title(type, m) + L"\n\n" + m;
    if (!diag.empty()) out += L"\n\n---\nTechnical details\n" + diag;
    return out;
}

// Largest message prefix whose URL still fits `limit` characters.
static std::wstring Fit(size_t limit, const std::wstring& message, const std::function<std::wstring(const std::wstring&, bool)>& build, bool& shortened) {
    std::wstring m = Clean(message);
    std::wstring url = build(m, false);
    shortened = false;
    if (url.size() <= limit) return url;
    shortened = true;
    size_t lo = 0, hi = m.size();
    while (lo < hi) {
        size_t mid = (lo + hi + 1) / 2;
        if (build(Cut(m, mid), true).size() <= limit) lo = mid; else hi = mid - 1;
    }
    return build(Cut(m, lo), true);
}

std::wstring IssuesListUrl(const std::wstring& repo) { return L"https://github.com/" + repo + L"/issues"; }

std::wstring IssueUrl(const std::wstring& repo, int type, const std::wstring& message, const std::wstring& diag, bool& shortened) {
    std::wstring title = Title(type, message);
    return Fit(6000, message, [&](const std::wstring& m, bool cut) {
        return L"https://github.com/" + repo + L"/issues/new?template=in-app-report.md&title=" + UrlEncode(title) + L"&body=" + UrlEncode(Body(m, diag, cut));
    }, shortened);
}

std::wstring MailtoUrl(const std::wstring& email, int type, const std::wstring& message, const std::wstring& diag, bool& shortened) {
    std::wstring subject = L"File Organizer: " + Title(type, message);
    return Fit(1800, message, [&](const std::wstring& m, bool cut) {
        return L"mailto:" + email + L"?subject=" + UrlEncode(subject) + L"&body=" + UrlEncode(Body(m, diag, cut));
    }, shortened);
}

}
