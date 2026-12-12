// Builds feedback reports and the links that deliver them. No UI and no network access in here.
#pragma once
#include <windows.h>
#include <string>
#include <vector>

namespace fb {

enum Type { Bug, Suggestion, Question, Other, TypeCount };
const wchar_t* TypeName(int type);          // "Bug", "Suggestion", ...

struct Env {
    std::wstring version, windows;
    bool dark = false, byMonth = false, shortcuts = false;
    int moved = -1, skipped = 0, failed = 0;   // moved < 0: nothing was run yet
    std::vector<std::wstring> problems;        // reasons only, never file names
};

std::wstring Diagnostics(const Env& env);
std::wstring Clean(const std::wstring& message);                           // line endings, control characters, trimming
std::wstring Title(int type, const std::wstring& message);                 // "[Bug] first line of the message"
std::wstring Body(const std::wstring& message, const std::wstring& diagnostics, bool shortened = false);
std::wstring FullReport(int type, const std::wstring& message, const std::wstring& diagnostics);   // for the clipboard

std::string Utf8(const std::wstring& s);
std::wstring UrlEncode(const std::wstring& s);

// GitHub "new issue" page with the report filled in. `shortened` is set if the message had to be cut to fit a URL.
std::wstring IssueUrl(const std::wstring& repo, int type, const std::wstring& message, const std::wstring& diagnostics, bool& shortened);
std::wstring IssuesListUrl(const std::wstring& repo);
std::wstring MailtoUrl(const std::wstring& email, int type, const std::wstring& message, const std::wstring& diagnostics, bool& shortened);

}
