#include "../src/feedback.h"
#include <cstdio>
using namespace fb;
static int failures = 0, checks = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++failures; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)
static bool Has(const std::wstring& s, const wchar_t* t) { return s.find(t) != std::wstring::npos; }

int main() {
    CHECK(UrlEncode(L"a b&c=d#e") == L"a%20b%26c%3Dd%23e");
    CHECK(UrlEncode(L"line\nbreak") == L"line%0Abreak");
    CHECK(UrlEncode(L"\x0939\x093F\x0902\x0926\x0940") == L"%E0%A4%B9%E0%A4%BF%E0%A4%82%E0%A4%A6%E0%A5%80");
    CHECK(UrlEncode(L"safe-_.~AZaz09") == L"safe-_.~AZaz09");
    CHECK(UrlEncode(L"\xD83D\xDE00") == L"%F0%9F%98%80");   // emoji (surrogate pair)

    CHECK(Clean(L"  hi\r\nthere\rfriend\x01\x07  ") == L"hi\nthere\nfriend");
    CHECK(Title(Bug, L"App crashes when I click Undo\nmore text") == L"[Bug] App crashes when I click Undo");
    CHECK(Title(Suggestion, L"") == L"[Suggestion] (no title)");
    std::wstring longTitle = Title(Question, std::wstring(300, L'x'));
    CHECK(longTitle.size() < 90); CHECK(longTitle.back() == 0x2026);
    CHECK(Title(Other, L"   \n  real line") == L"[Feedback] real line");
    // never split an emoji when shortening
    std::wstring emojis; for (int i = 0; i < 100; ++i) emojis += L"\xD83D\xDE00";
    std::wstring t = Title(Bug, emojis); CHECK(!(t[t.size() - 2] >= 0xD800 && t[t.size() - 2] <= 0xDBFF));

    Env env; env.version = L"1.3.0"; env.windows = L"Windows 11 (build 22631), 64-bit"; env.moved = 10; env.skipped = 2; env.failed = 3;
    env.problems = { L"File is open in another program", L"File is open in another program", L"Disk is full" };
    std::wstring d = Diagnostics(env);
    CHECK(Has(d, L"App version: 1.3.0")); CHECK(Has(d, L"10 moved, 2 skipped, 3 failed")); CHECK(Has(d, L"File is open in another program (x2)"));
    CHECK(!Has(d, L"C:\\")); CHECK(!Has(d, L"\\Users"));
    Env none; none.version = L"1"; none.windows = L"w"; CHECK(Has(Diagnostics(none), L"none in this session"));

    std::wstring b = Body(L"It broke", d); CHECK(Has(b, L"It broke")); CHECK(Has(b, L"<details>")); CHECK(Has(b, L"App version"));
    CHECK(!Has(Body(L"x", L""), L"<details>"));
    CHECK(Has(FullReport(Bug, L"msg", d), L"[Bug] msg"));

    bool cut = false;
    std::wstring url = IssueUrl(L"Tombytee/FileOrganizer", Bug, L"Short report", d, cut);
    CHECK(!cut); CHECK(url.compare(0, 62, L"https://github.com/Tombytee/FileOrganizer/issues/new?template=") == 0);
    CHECK(Has(url, L"title=%5BBug%5D%20Short%20report")); CHECK(url.find(L' ') == std::wstring::npos); CHECK(url.find(L'\n') == std::wstring::npos);
    CHECK(IssuesListUrl(L"a/b") == L"https://github.com/a/b/issues");

    // huge messages: always fits, keeps diagnostics, flags the cut
    std::wstring huge; for (int i = 0; i < 5000; ++i) huge += L"\x0939\x093F\x0902 word ";
    std::wstring u2 = IssueUrl(L"Tombytee/FileOrganizer", Suggestion, huge, d, cut);
    CHECK(cut); CHECK(u2.size() <= 6000); CHECK(Has(u2, L"Technical%20details")); CHECK(Has(u2, L"shortened"));
    std::wstring u3 = IssueUrl(L"Tombytee/FileOrganizer", Bug, emojis + emojis + emojis + emojis + emojis + emojis, d, cut);
    CHECK(u3.size() <= 6000); CHECK(u3.find(L"%ED%A0") == std::wstring::npos);   // no lone surrogate encoded
    // emoji-heavy exact-limit fuzz
    for (int n = 1; n < 400; n += 37) { std::wstring m; for (int i = 0; i < n * 10; ++i) m += L"\xD83D\xDE00x"; CHECK(IssueUrl(L"o/r", Bug, m, d, cut).size() <= 6000); }

    std::wstring mail = MailtoUrl(L"me@example.com", Question, huge, d, cut);
    CHECK(mail.compare(0, 31, L"mailto:me@example.com?subject=F") == 0); CHECK(mail.size() <= 1800); CHECK(cut);

    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
