#include "../src/engine.h"
#include <cstdio>
#include <map>
#include <string>
using namespace fo;

static int failures = 0, checks = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++failures; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

static void Put(const std::wstring& p, const std::string& body, DWORD attr = FILE_ATTRIBUTE_NORMAL) {
    HANDLE h = CreateFileW(LongPath(p).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, attr, nullptr);
    if (h == INVALID_HANDLE_VALUE) { printf("cannot create test file, error %lu\n", GetLastError()); ++failures; return; }
    DWORD n; WriteFile(h, body.data(), (DWORD)body.size(), &n, nullptr); CloseHandle(h);
}
static std::string Get(const std::wstring& p) {
    HANDLE h = CreateFileW(LongPath(p).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return "<missing>";
    std::string out(100000, 0); DWORD n = 0; ReadFile(h, &out[0], (DWORD)out.size(), &n, nullptr); CloseHandle(h);
    out.resize(n); return out;
}
static bool Exists(const std::wstring& p) { return GetFileAttributesW(LongPath(p).c_str()) != INVALID_FILE_ATTRIBUTES; }
static void Mk(const std::wstring& p) { CreateDirectoryW(LongPath(p).c_str(), nullptr); }
// multiset of file contents under a tree: proves nothing was lost or altered
static void Contents(const std::wstring& dir, std::multimap<std::string, int>& out) {
    WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(LongPath(Join(dir, L"*")).c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        std::wstring n = fd.cFileName; if (n == L"." || n == L"..") continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) Contents(Join(dir, n), out);
        else out.emplace(Get(Join(dir, n)), 0);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}
static size_t Count(const std::wstring& dir) { std::multimap<std::string, int> m; Contents(dir, m); return m.size(); }
static const Entry* Find(const Result& r, const wchar_t* name) { for (auto& e : r.entries) if (e.name == name) return &e; return nullptr; }

int main() {
    std::wstring base = L"C:\\fo_tests_" + std::to_wstring(GetTickCount()) + L"_" + std::to_wstring(GetCurrentProcessId());
    Mk(base);

    // categories
    struct { const wchar_t* n; int c; } cases[] = {
        {L"a.JPG",Images},{L"a.heic",Images},{L"a.svg",Images},{L"a.mkv",Videos},{L"a.flac",Music},{L"a.pdf",Documents},{L"a.xlsx",Documents},
        {L"a.apk",Software},{L"a.xapk",Software},{L"a.exe",Software},{L"a.msi",Software},{L"a.tar.gz",Archives},{L"a.7z",Archives},{L"a.iso",Archives},
        {L"a.html",WebFiles},{L"a.css",WebFiles},{L"a.js",WebFiles},{L"a.py",Code},{L"a.json",Code},{L"a.ts",Code},{L"a.woff2",Fonts},{L"a.ttf",Fonts},
        {L"a.psd",Design},{L"a.fig",Design},{L"a.xyz",Others},{L"noext",Others},{L"trailing.",Others}};
    for (auto& c : cases) { if (CategoryFor(c.n) != c.c) wprintf(L"category: %ls\n", c.n); CHECK(CategoryFor(c.n) == c.c); }
    CHECK(NumberedName(L"a.txt", 1) == L"a (1).txt");
    CHECK(NumberedName(L"x.tar.gz", 2) == L"x (2).tar.gz");
    CHECK(NumberedName(L"noext", 3) == L"noext (3)");
    CHECK(NumberedName(std::wstring(251, L'a') + L".txt", 1).size() == 255);

    // main run: duplicates, existing folders, skips, subfolders, unicode, long names
    std::wstring d = Join(base, L"main"); Mk(d);
    Put(Join(d, L"photo.jpg"), "new photo");
    Mk(Join(d, L"Images")); Put(Join(d, L"Images\\photo.jpg"), "old photo"); Put(Join(d, L"Images\\photo (1).jpg"), "older photo");
    Mk(Join(d, L"MyProject")); Put(Join(d, L"MyProject\\keep.png"), "nested");
    Put(Join(d, L"report.pdf"), "pdf"); Put(Join(d, L"app.apk"), "apk"); Put(Join(d, L"mystery.qqq"), "mystery");
    Put(Join(d, L"README"), "readme"); Put(Join(d, L"\x0993\x0921\x093C\x093F\x0936\x093E \u2728.mp3"), "unicode");
    Put(Join(d, std::wstring(200, L'n') + L".txt"), "long");
    Put(Join(d, L"secret.txt"), "hidden", FILE_ATTRIBUTE_HIDDEN);
    Put(Join(d, L"desktop.ini"), "ini", FILE_ATTRIBUTE_SYSTEM);
    Put(Join(d, L"movie.mp4.crdownload"), "partial"); Put(Join(d, L"Chrome.lnk"), "lnk"); Put(Join(d, L".env"), "env");
    std::string tsv(400, 'x'); tsv[0] = tsv[188] = tsv[376] = 0x47; Put(Join(d, L"clip.ts"), tsv);
    Put(Join(d, L"code.ts"), "export const a = 1;");

    std::multimap<std::string, int> before, after;
    Contents(d, before);
    Scan s = ScanFolder(d, Options{});
    CHECK(s.error.empty()); CHECK(s.folders == 2);
    std::wstring journal = Join(base, L"journal1.txt");
    size_t ticks = 0;
    Result r = Organize(s, journal, [&](size_t, size_t, const std::wstring&) { ++ticks; }, nullptr);
    for (auto& e : r.entries) if (e.status == Status::Failed) wprintf(L"failed: %ls %ls\n", e.name.c_str(), e.detail.c_str());
    CHECK(r.failed == 0); CHECK(r.moved == 9); CHECK(r.skipped == 5); CHECK(r.renamed == 1); CHECK(r.journalOk);
    CHECK(ticks == s.items.size() + 1);
    CHECK(Get(Join(d, L"Images\\photo.jpg")) == "old photo");
    CHECK(Get(Join(d, L"Images\\photo (1).jpg")) == "older photo");
    CHECK(Get(Join(d, L"Images\\photo (2).jpg")) == "new photo");
    CHECK(Get(Join(d, L"MyProject\\keep.png")) == "nested");
    CHECK(Get(Join(d, L"Documents\\report.pdf")) == "pdf");
    CHECK(Get(Join(d, L"Software\\app.apk")) == "apk");
    CHECK(Get(Join(d, L"Others\\mystery.qqq")) == "mystery");
    CHECK(Get(Join(d, L"Others\\README")) == "readme");
    CHECK(Get(Join(d, L"Videos\\clip.ts")) == tsv);
    CHECK(Exists(Join(d, L"Code\\code.ts")));
    CHECK(Exists(Join(d, L"Music\\\x0993\x0921\x093C\x093F\x0936\x093E \u2728.mp3")));
    CHECK(Exists(Join(d, L"Documents\\" + std::wstring(200, L'n') + L".txt")));
    for (auto n : { L"secret.txt", L"desktop.ini", L"movie.mp4.crdownload", L"Chrome.lnk", L".env" }) CHECK(Exists(Join(d, n)));
    Contents(d, after); CHECK(before == after);

    // second run moves nothing new
    Result again = Organize(ScanFolder(d, Options{}), Join(base, L"journal_none.txt"), nullptr, nullptr);
    CHECK(again.moved == 0); CHECK(!Exists(Join(base, L"journal_none.txt")));

    // undo restores, and does not overwrite a new file that took the old name
    Put(Join(d, L"report.pdf"), "a newer report");
    Result u = Undo(journal, nullptr, nullptr);
    CHECK(u.failed == 0); CHECK(u.moved == 9); CHECK(u.renamed == 1);
    CHECK(Get(Join(d, L"report.pdf")) == "a newer report");
    CHECK(Get(Join(d, L"report (1).pdf")) == "pdf");
    CHECK(Get(Join(d, L"photo.jpg")) == "new photo");
    CHECK(Get(Join(d, L"Images\\photo.jpg")) == "old photo");
    after.clear(); Contents(d, after); CHECK(after.size() == before.size() + 1);

    // shortcuts opt-in
    Options with; with.includeShortcuts = true;
    Organize(ScanFolder(d, with), L"", nullptr, nullptr);
    CHECK(Exists(Join(d, L"Others\\Chrome.lnk")));

    // a FILE occupying a category name
    std::wstring c = Join(base, L"clash"); Mk(c);
    Put(Join(c, L"Others"), "i am a file"); Put(Join(c, L"Images"), "me too", FILE_ATTRIBUTE_HIDDEN); Put(Join(c, L"p.png"), "png");
    Result rc = Organize(ScanFolder(c, Options{}), L"", nullptr, nullptr);
    CHECK(rc.failed == 0); CHECK(rc.moved == 2); CHECK(Get(Join(c, L"Images")) == "me too");
    CHECK(Get(Join(c, L"Images (1)\\p.png")) == "png");
    CHECK(Count(c) == 3);

    // locked file fails cleanly; others still move
    std::wstring l = Join(base, L"locked"); Mk(l);
    Put(Join(l, L"busy.txt"), "busy"); Put(Join(l, L"free.txt"), "free");
    HANDLE lock = CreateFileW(Join(l, L"busy.txt").c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    Result rl = Organize(ScanFolder(l, Options{}), L"", nullptr, nullptr);
    CloseHandle(lock);
    CHECK(rl.moved == 1); CHECK(rl.failed == 1);
    CHECK(Find(rl, L"busy.txt") && Find(rl, L"busy.txt")->status == Status::Failed);
    CHECK(Get(Join(l, L"busy.txt")) == "busy");

    // file removed or replaced by a folder between preview and move; file added after preview
    std::wstring g = Join(base, L"changed"); Mk(g);
    Put(Join(g, L"gone.txt"), "1"); Put(Join(g, L"turns.txt"), "2");
    Scan sg = ScanFolder(g, Options{});
    DeleteFileW(Join(g, L"gone.txt").c_str()); DeleteFileW(Join(g, L"turns.txt").c_str()); Mk(Join(g, L"turns.txt"));
    Put(Join(g, L"late.txt"), "late");
    Result rg = Organize(sg, L"", nullptr, nullptr);
    CHECK(rg.skipped == 2); CHECK(rg.moved == 0); CHECK(rg.failed == 0);
    CHECK(Exists(Join(g, L"turns.txt"))); CHECK(Exists(Join(g, L"late.txt")));

    // cancel part way
    std::wstring k = Join(base, L"cancel"); Mk(k);
    for (int i = 0; i < 10; ++i) Put(Join(k, L"f" + std::to_wstring(i) + L".txt"), std::to_string(i));
    std::atomic<bool> stop{ false };
    Result rk = Organize(ScanFolder(k, Options{}), L"", [&](size_t done, size_t, const std::wstring&) { if (done == 3) stop = true; }, &stop);
    CHECK(rk.cancelled); CHECK(rk.moved == 3); CHECK(rk.skipped == 7); CHECK(Count(k) == 10);

    // volume
    std::wstring m = Join(base, L"many"); Mk(m);
    const wchar_t* ex[] = { L".jpg", L".mp4", L".mp3", L".pdf", L".zip", L".bin" };
    for (int i = 0; i < 3000; ++i) Put(Join(m, L"file" + std::to_wstring(i) + ex[i % 6]), std::to_string(i));
    DWORD t0 = GetTickCount();
    Scan sm = ScanFolder(m, Options{});
    DWORD t1 = GetTickCount();
    Result rm = Organize(sm, Join(base, L"journal_many.txt"), nullptr, nullptr);
    printf("3000 files: scan %lu ms, organize %lu ms\n", t1 - t0, GetTickCount() - t1);
    CHECK(rm.moved == 3000); CHECK(rm.failed == 0); CHECK(Count(m) == 3000);

    // protected and invalid folders
    CHECK(!ProtectedReason(L"C:\\").empty());
    CHECK(!ProtectedReason(L"C:\\Windows").empty());
    CHECK(!ProtectedReason(L"c:\\windows\\system32").empty());
    CHECK(!ProtectedReason(L"C:\\Program Files").empty());
    wchar_t appdata[MAX_PATH]; GetEnvironmentVariableW(L"LOCALAPPDATA", appdata, MAX_PATH);
    CHECK(!ProtectedReason(appdata).empty());
    CHECK(ProtectedReason(d).empty());
    CHECK(!ScanFolder(Join(base, L"nope"), Options{}).error.empty());
    Scan forged; forged.folder = L"C:\\Windows"; forged.items.push_back({ L"win.ini", 1, Documents, L"", L"" });
    CHECK(Organize(forged, L"", nullptr, nullptr).moved == 0);

    // tampered journal cannot reach outside its folder
    std::wstring bad = Join(base, L"bad.txt");
    std::wstring body = d + L"\n..\\evil.txt\tDocuments\\report.pdf\nok.txt\t..\\locked\\busy.txt\n";
    Put(bad, std::string((const char*)body.data(), body.size() * 2));
    Result rb = Undo(bad, nullptr, nullptr);
    CHECK(rb.moved == 0); CHECK(rb.failed == 2); CHECK(Exists(Join(l, L"busy.txt")));

    // undo record survives an unavailable folder
    std::wstring gone = Join(base, L"unplugged.txt");
    std::wstring gbody = Join(base, L"not-there") + L"\na.txt\tDocuments\\a.txt\n";
    Put(gone, std::string((const char*)gbody.data(), gbody.size() * 2));
    CHECK(Undo(gone, nullptr, nullptr).failed == 1);

    // an edited or replaced file is not pulled back by undo
    std::wstring ed = Join(base, L"edited"); Mk(ed); Put(Join(ed, L"r.pdf"), "one"); Put(Join(ed, L"s.pdf"), "two");
    std::wstring ej = Join(base, L"journal_ed.txt");
    Organize(ScanFolder(ed, Options{}), ej, nullptr, nullptr);
    DeleteFileW(Join(ed, L"Documents\\r.pdf").c_str()); Put(Join(ed, L"Documents\\r.pdf"), "a different file");
    Result ue = Undo(ej, nullptr, nullptr);
    CHECK(ue.moved == 1); CHECK(ue.skipped == 1); CHECK(Get(Join(ed, L"Documents\\r.pdf")) == "a different file");

    // failed moves leave no undo entries; an unwritable record stops all moves
    std::wstring nr = Join(base, L"norecord"); Mk(nr); Put(Join(nr, L"a.txt"), "a");
    Result rn = Organize(ScanFolder(nr, Options{}), Join(base, L"no\\such\\dir\\j.txt"), nullptr, nullptr);
    CHECK(rn.moved == 0); CHECK(rn.failed == 1); CHECK(!rn.journalOk); CHECK(Get(Join(nr, L"a.txt")) == "a");
    std::wstring lj = Join(base, L"journal_locked.txt");
    HANDLE hold = CreateFileW(Join(nr, L"a.txt").c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    Organize(ScanFolder(nr, Options{}), lj, nullptr, nullptr);
    CloseHandle(hold);
    std::wstring jf; std::vector<Move> jm; CHECK(ReadJournal(lj, jf, jm)); CHECK(jm.empty());
    CHECK(!ProtectedReason(L"\\\\localhost\\C$\\Windows").empty());

    // month folders: file dated March 2024 goes to Images\\2024-03, names still never overwritten, undo restores
    std::wstring mo = Join(base, L"months"); Mk(mo);
    Put(Join(mo, L"a.jpg"), "march"); Put(Join(mo, L"b.pdf"), "pdf");
    { HANDLE h = CreateFileW(Join(mo, L"a.jpg").c_str(), FILE_WRITE_ATTRIBUTES, 0, nullptr, OPEN_EXISTING, 0, nullptr);
      SYSTEMTIME st{}; st.wYear = 2024; st.wMonth = 3; st.wDay = 15; st.wHour = 12; FILETIME ft, utc; SystemTimeToFileTime(&st, &ft);
      LocalFileTimeToFileTime(&ft, &utc); SetFileTime(h, nullptr, nullptr, &utc); CloseHandle(h); }
    Mk(Join(mo, L"Images")); Mk(Join(mo, L"Images\\2024-03")); Put(Join(mo, L"Images\\2024-03\\a.jpg"), "already here");
    Options bm; bm.byMonth = true;
    std::wstring mj = Join(base, L"journal_month.txt");
    Result rmo = Organize(ScanFolder(mo, bm), mj, nullptr, nullptr);
    CHECK(rmo.failed == 0); CHECK(rmo.moved == 2);
    CHECK(Get(Join(mo, L"Images\\2024-03\\a.jpg")) == "already here");
    CHECK(Get(Join(mo, L"Images\\2024-03\\a (1).jpg")) == "march");
    SYSTEMTIME now; GetLocalTime(&now); wchar_t ym[16]; swprintf(ym, 16, L"%04d-%02d", now.wYear, now.wMonth);
    CHECK(Get(Join(mo, std::wstring(L"Documents\\") + ym + L"\\b.pdf")) == "pdf");
    Result umo = Undo(mj, nullptr, nullptr);
    CHECK(umo.failed == 0); CHECK(umo.moved == 2);
    CHECK(Get(Join(mo, L"a.jpg")) == "march"); CHECK(Get(Join(mo, L"b.pdf")) == "pdf");
    CHECK(Get(Join(mo, L"Images\\2024-03\\a.jpg")) == "already here");

    // program folder warning
    std::wstring w = Join(base, L"prog"); Mk(w); Put(Join(w, L"game.dll"), "d");
    CHECK(!ScanFolder(w, Options{}).warning.empty());

    printf("%d checks, %d failures\n", checks, failures);
    wprintf(L"test data: %ls\n", base.c_str());
    return failures ? 1 : 0;
}
