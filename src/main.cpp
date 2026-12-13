// File Organizer - Win32 + GDI+ user interface. Custom drawn, no runtime dependencies.
#include "engine.h"
#include "updater.h"
#include "feedback.h"
#include "version.h"
#include <windowsx.h>
#include <objidl.h>
#include <shlobj.h>
#include <knownfolders.h>
#include <shellapi.h>
#include <algorithm>
namespace Gdiplus { using std::min; using std::max; }
#include <gdiplus.h>
#include <atomic>
#include <cmath>
#include <memory>
#include <thread>

using namespace Gdiplus;
using std::wstring;

#define WM_SCANNED   (WM_APP + 1)
#define WM_PROGRESS  (WM_APP + 2)
#define WM_FINISHED  (WM_APP + 3)
#define WM_UPDATE    (WM_APP + 4)
#define WM_SENDKEY   (WM_APP + 6)
#define WM_TITLEBAR  (WM_APP + 9)
static const wchar_t* kClass = L"FileOrganizerMainWindow";
static const wchar_t* kRegKey = L"Software\\FileOrganizer";
static const float kSide = 200;   // sidebar width in DIPs

// ------------------------------------------------------------------ state
enum class Page { Organize, Rules, History, Settings };
enum class View { Main, Review, Confirm, Working, Summary, Message, Feedback, Sent };
static bool IsModal(View v) { return v >= View::Confirm; }

// Buttons with a variable number of copies (tiles, rows ...) carry an index in Hit::arg, stored as index + 1.
enum Id { None,
          NavOrganize, NavRules, NavHistory, NavSettings, BtnFeedback, BtnUpdate,
          BtnSelect, BtnRefresh, BtnOpen, BtnUndo, BtnOrganize, BtnQuick, BtnTile, ChkShortcuts, ChkMonth, ChkAutoUpdate,
          BtnBack, BtnFilter, RowCheck, BtnSelAll, BtnSelNone, BtnMove,
          BtnHistUndo, BtnHistOpen,
          ThemeSys, ThemeLight, ThemeDark, BtnAccent, BtnRepo,
          BtnCancel, BtnConfirm, BtnStop, BtnDone,
          BtnType0, BtnType1, BtnType2, BtnType3, ChkDiag, BtnSend, BtnCopy, BtnIssues, BtnEmail, BtnReport, BtnReopen,
          IdCount };

struct Hit { Id id; RectF r; bool enabled; int arg = 0; };
struct Quick { wstring name, path; };
struct UpdMsg { int kind; bool manual; wstring text; wstring path; };   // kind: 0 up to date, 1 error, 2 downloading, 3 ready
struct ScanMsg { int id; fo::Scan scan; };

static struct App {
    HWND hwnd = nullptr;
    float scale = 1.0f;
    bool dark = false, anim = true;
    int themeMode = 0, accent = 0;          // themeMode: 0 follow Windows, 1 light, 2 dark
    Page page = Page::Organize;
    View view = View::Main, under = View::Main;   // `under`: the page a dialog was opened over
    fo::Options opt;
    wstring folder;
    fo::Scan scan;
    std::vector<char> excl;                 // files the user unticked in the review list
    bool scanning = false;
    int scanId = 0;
    std::vector<Quick> quick;
    std::vector<fo::Run> runs;
    // undo / work / summary
    bool undoMode = false;
    wstring undoJournal, undoFolder;
    size_t undoCount = 0;
    std::thread worker;
    std::atomic<bool> cancel{ false };
    std::atomic<size_t> done{ 0 }, total{ 0 };
    SRWLOCK lock = SRWLOCK_INIT;
    wstring currentName;
    fo::Result result;
    wstring messageTitle, messageText;
    bool closeAfter = false;
    // rules
    std::vector<wstring> rulesErrors;
    // ui
    std::vector<Hit> hits;
    std::vector<std::pair<RectF, int>> rows;   // review list rows -> item index
    Id hot = None, pressed = None, focus = None;
    int hotArg = 0, pressedArg = 0, focusArg = 0;
    float hover[IdCount] = {};
    float modal = 0, shownProgress = 0;
    ULONGLONG openedAt = 0;
    int scroll[3] = {}, scrollMax[3] = {};      // 0 review, 1 history, 2 summary
    int sumFilter = 0, rvFilter = 0;
    RectF tabs[3];
    bool animating = false;
    // updates
    enum class Upd { Idle, Checking, Downloading, Ready } upd = Upd::Idle;
    wstring updVersion, updPath;
    bool relaunch = false, ending = false;
    // feedback
    int fbType = 0, sentKind = 0;      // sentKind: 0 GitHub opened, 1 email opened, 2 browser failed, 3 no repository configured
    bool fbDiag = true, hasRun = false, sentCut = false;
    wstring sentUrl;
    ULONGLONG copiedUntil = 0;
} app;
static HWND gEdit = nullptr, gRules = nullptr;   // feedback text box, rules editor (real Windows edit controls)
static WNDPROC gEditOrig = nullptr;
static HFONT gEditFont = nullptr, gRulesFont = nullptr;
static HBRUSH gEditBrush = nullptr;
static bool gEditBrushDark = false;

// ------------------------------------------------------------------ colours
struct Theme { Color bg, side, card, border, text, muted, accent, accentHot, onAccent, hotFill, track, warn, warnBg, ok, bad; };
static Color Rgb(unsigned v, BYTE a = 255) { return Color(a, (v >> 16) & 255, (v >> 8) & 255, v & 255); }
static Color Mix(Color a, Color b, float t) {
    auto m = [t](int x, int y) { return (BYTE)(x + (y - x) * t); };
    return Color(m(a.GetA(), b.GetA()), m(a.GetR(), b.GetR()), m(a.GetG(), b.GetG()), m(a.GetB(), b.GetB()));
}
static const unsigned kAccentLight[6] = { 0x0067c0, 0x00857a, 0x6b4fd8, 0xc2255c, 0xc2570c, 0x2b8a3e };
static const unsigned kAccentDark[6]  = { 0x4cb0f9, 0x3cc5b8, 0xa793ff, 0xff7ba7, 0xffa04d, 0x5fd08a };
static Theme T() {
    int a = std::min(std::max(app.accent, 0), 5);
    Theme t;
    if (app.dark) {
        t = { Rgb(0x1c1c1e), Rgb(0x141416), Rgb(0x262629), Rgb(0x39393d), Rgb(0xf3f3f4), Rgb(0xa2a2aa), Rgb(kAccentDark[a]), Color(), Rgb(0x08121c),
              Rgb(0x333337), Rgb(0x3b3b40), Rgb(0xf5c451), Rgb(0x3a3120), Rgb(0x5fd08a), Rgb(0xff7b72) };
        t.accentHot = Mix(t.accent, Rgb(0xffffff), 0.2f);
    } else {
        t = { Rgb(0xf5f5f7), Rgb(0xebecf0), Rgb(0xffffff), Rgb(0xe1e1e6), Rgb(0x1a1a1c), Rgb(0x62626b), Rgb(kAccentLight[a]), Color(), Rgb(0xffffff),
              Rgb(0xeeeef2), Rgb(0xe2e2e7), Rgb(0x8a5a00), Rgb(0xfff4d6), Rgb(0x107c41), Rgb(0xc42b1c) };
        t.accentHot = Mix(t.accent, Rgb(0x000000), 0.18f);
    }
    return t;
}
// tile 0..10 are the built-in categories, 11 is "Custom rules"
static const unsigned kCatColor[12] = { 0x2f9e6e, 0xd6455d, 0xb35bc9, 0x2b7cd3, 0x5865d8, 0xc98a1b, 0x0e93a8, 0x5c8a2e, 0x8a6d5a, 0xe0662b, 0x7a7f8c, 0xc23d8f };
static const int kCustom = 11;

// ------------------------------------------------------------------ settings
static DWORD RegGet(const wchar_t* key, const wchar_t* name, DWORD fallback) {
    DWORD v = 0, size = sizeof v;
    return RegGetValueW(HKEY_CURRENT_USER, key, name, RRF_RT_REG_DWORD, nullptr, &v, &size) == ERROR_SUCCESS ? v : fallback;
}
static wstring RegGetStr(const wchar_t* name) {
    wchar_t buf[4096] = L"";
    DWORD size = sizeof buf;
    return RegGetValueW(HKEY_CURRENT_USER, kRegKey, name, RRF_RT_REG_SZ, nullptr, buf, &size) == ERROR_SUCCESS ? buf : L"";
}
static void RegSet(const wchar_t* name, DWORD v) { RegSetKeyValueW(HKEY_CURRENT_USER, kRegKey, name, REG_DWORD, &v, sizeof v); }
static void RegSetStr(const wchar_t* name, const wstring& v) {
    RegSetKeyValueW(HKEY_CURRENT_USER, kRegKey, name, REG_SZ, v.c_str(), (DWORD)((v.size() + 1) * sizeof(wchar_t)));
}
static bool SystemIsDark() { return RegGet(L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme", 1) == 0; }
static void EvalTheme() { app.dark = app.themeMode == 2 || (app.themeMode == 0 && SystemIsDark()); }

// undo records live in %LOCALAPPDATA%\FileOrganizer\history
static wstring HistoryDir() {
    wchar_t buf[MAX_PATH] = L"";
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, buf))) return L"";
    wstring dir = fo::Join(buf, L"FileOrganizer");
    CreateDirectoryW(dir.c_str(), nullptr);
    dir = fo::Join(dir, L"history");
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}
static wstring NewJournalPath() {
    wstring dir = HistoryDir();
    if (dir.empty()) return L"";
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t name[64];
    swprintf(name, 64, L"%04d%02d%02d-%02d%02d%02d-%03d-%lu.journal", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond,
             t.wMilliseconds, GetCurrentProcessId());
    return fo::Join(dir, name);
}
static void RefreshRuns() { app.runs = fo::ListHistory(HistoryDir()); }
static int LastUndoable() {
    for (size_t i = 0; i < app.runs.size(); ++i) if (!app.runs[i].undone) return (int)i;
    return -1;
}

// ------------------------------------------------------------------ helpers
static wstring Num(unsigned long long n) {
    wstring s = std::to_wstring(n);
    for (int i = (int)s.size() - 3; i > 0; i -= 3) s.insert(i, L",");
    return s;
}
static wstring Files(size_t n) { return Num(n) + (n == 1 ? L" file" : L" files"); }
static wstring HumanSize(unsigned long long b) {
    const wchar_t* u[] = { L"B", L"KB", L"MB", L"GB", L"TB" };
    double v = (double)b;
    int i = 0;
    while (v >= 1024 && i < 4) { v /= 1024; ++i; }
    wchar_t out[32];
    swprintf(out, 32, (i == 0 || v >= 100) ? L"%.0f %ls" : L"%.1f %ls", v, u[i]);
    return out;
}
static wstring DateText(const SYSTEMTIME& t) {
    static const wchar_t* mon[] = { L"Jan", L"Feb", L"Mar", L"Apr", L"May", L"Jun", L"Jul", L"Aug", L"Sep", L"Oct", L"Nov", L"Dec" };
    wchar_t b[64];
    swprintf(b, 64, L"%d %ls %d, %02d:%02d", t.wDay, mon[(t.wMonth + 11) % 12], t.wYear, t.wHour, t.wMinute);
    return b;
}
struct Totals {
    size_t files = 0, move = 0, skip = 0, selected = 0;
    unsigned long long bytes = 0, selectedBytes = 0;
    size_t count[12] = {};
    unsigned long long size[12] = {};
};
static Totals Sum() {
    Totals t;
    for (size_t i = 0; i < app.scan.items.size(); ++i) {
        const auto& it = app.scan.items[i];
        ++t.files;
        t.bytes += it.size;
        if (!it.skipReason.empty()) { ++t.skip; continue; }
        ++t.move;
        int tile = it.folder.empty() ? it.category : kCustom;
        ++t.count[tile];
        t.size[tile] += it.size;
        if (i < app.excl.size() && !app.excl[i]) { ++t.selected; t.selectedBytes += it.size; }
    }
    return t;
}
// review list filter: 0 all files that will move, 1..11 category, 12 custom rules, 13 files that stay
static std::vector<int> VisibleItems(int filter) {
    std::vector<int> v;
    for (size_t i = 0; i < app.scan.items.size(); ++i) {
        const auto& it = app.scan.items[i];
        bool stays = !it.skipReason.empty();
        bool ok = filter == 13 ? stays : !stays && (filter == 0 || (filter == 12 ? !it.folder.empty() : it.folder.empty() && it.category == filter - 1));
        if (ok) v.push_back((int)i);
    }
    return v;
}
static wstring Destination(const fo::Item& it) {
    wstring d = it.folder.empty() ? wstring(fo::CategoryName(it.category)) : it.folder;
    if (!it.month.empty()) d += L"\\" + it.month;
    return d;
}

static void Redraw() { InvalidateRect(app.hwnd, nullptr, FALSE); }
static void Animate() {
    if (!app.animating) { app.animating = true; SetTimer(app.hwnd, 1, 16, nullptr); }
    Redraw();
}
static void Open(View v) {
    if (!IsModal(app.view) && IsModal(v)) { app.modal = app.anim ? 0.0f : 1.0f; app.under = app.view; }
    app.view = v;
    app.openedAt = GetTickCount64();
    app.hits.clear();   // buttons of the previous screen must not receive queued clicks
    app.focus = None;
    app.pressed = None;
    app.hot = None;
    if (v == View::Summary) app.scroll[2] = 0;
    if (v == View::Review) app.scroll[0] = 0;
    Animate();
}
static void Message(const wstring& title, const wstring& text) {
    app.messageTitle = title;
    app.messageText = text;
    Open(View::Message);
}
static void GoPage(Page p) {
    app.page = p;
    if (IsModal(app.view)) Open(View::Main); else if (app.view != View::Main) Open(View::Main);
    app.focus = None;
    if (p == Page::History) { RefreshRuns(); app.scroll[1] = 0; }
    Animate();
}

// ------------------------------------------------------------------ work
static void StartScan() {
    if (app.folder.empty()) return;
    app.scanning = true;
    int id = ++app.scanId;
    app.scan = fo::Scan();
    app.excl.clear();
    HWND hwnd = app.hwnd;
    wstring folder = app.folder;
    fo::Options opt = app.opt;
    // detached: a slow or disconnected drive must never freeze the window
    std::thread([hwnd, folder, opt, id] {
        auto* m = new ScanMsg{ id, fo::ScanFolder(folder, opt) };
        if (!PostMessageW(hwnd, WM_SCANNED, 0, (LPARAM)m)) delete m;
    }).detach();
    Redraw();
}
static void SetFolder(const wstring& f) {
    app.folder = f;
    RegSetStr(L"LastFolder", f);
    if (app.view == View::Review) Open(View::Main);
    StartScan();
}
static void PickFolder() {
    IFileOpenDialog* dlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_IFileOpenDialog, (void**)&dlg))) {
        Message(L"Folder picker unavailable", L"Windows could not open the folder picker. You can drag a folder onto this window instead.");
        return;
    }
    DWORD flags = 0;
    dlg->GetOptions(&flags);
    dlg->SetOptions(flags | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    dlg->SetTitle(L"Select a folder to organize");
    if (SUCCEEDED(dlg->Show(app.hwnd))) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dlg->GetResult(&item))) {
            PWSTR path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
                SetFolder(path);
                CoTaskMemFree(path);
            }
            item->Release();
        }
    }
    dlg->Release();
    Redraw();
}
static void LoadQuick() {
    struct { REFKNOWNFOLDERID id; const wchar_t* name; } list[] = {
        { FOLDERID_Downloads, L"Downloads" }, { FOLDERID_Desktop, L"Desktop" }, { FOLDERID_Documents, L"Documents" },
        { FOLDERID_Pictures, L"Pictures" }, { FOLDERID_Videos, L"Videos" }, { FOLDERID_Music, L"Music" } };
    for (auto& e : list) {
        PWSTR p = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(e.id, 0, nullptr, &p)) && p) {
            if (GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES) app.quick.push_back({ e.name, p });
            CoTaskMemFree(p);
        }
    }
}
static void StartWork() {
    wstring journal = app.undoMode ? app.undoJournal : NewJournalPath();
    if (journal.empty()) {
        Message(L"Cannot start", L"The undo record could not be created, so no files were moved.");
        return;
    }
    app.cancel = false;
    app.done = 0;
    app.total = app.undoMode ? app.undoCount : app.scan.items.size();
    app.shownProgress = 0;
    app.currentName.clear();
    fo::Scan scan = app.scan;
    for (size_t i = 0; i < scan.items.size() && i < app.excl.size(); ++i)
        if (app.excl[i] && scan.items[i].skipReason.empty()) scan.items[i].skipReason = L"Left out by you";
    Open(View::Working);
    HWND hwnd = app.hwnd;
    bool undo = app.undoMode;
    if (app.worker.joinable()) app.worker.join();
    app.worker = std::thread([hwnd, undo, scan, journal] {
        DWORD last = 0;
        fo::Progress progress = [&](size_t done, size_t total, const wstring& name) {
            app.done = done;
            app.total = total;
            DWORD now = GetTickCount();
            if (now - last < 50 && done != total) return;   // keep the UI cheap on slow PCs
            last = now;
            AcquireSRWLockExclusive(&app.lock);
            app.currentName = name;
            ReleaseSRWLockExclusive(&app.lock);
            PostMessageW(hwnd, WM_PROGRESS, 0, 0);
        };
        auto* r = new fo::Result(undo ? fo::Undo(journal, progress, &app.cancel) : fo::Organize(scan, journal, progress, &app.cancel));
        if (undo && !r->cancelled && r->failed == 0) MoveFileExW(journal.c_str(), (journal + L".undone").c_str(), 0);
        if (!PostMessageW(hwnd, WM_FINISHED, 0, (LPARAM)r)) delete r;
    });
}
static void PrepareUndo(int run) {
    if (run < 0 || run >= (int)app.runs.size() || app.runs[run].undone) return;
    app.undoMode = true;
    app.undoJournal = app.runs[run].path;
    app.undoFolder = app.runs[run].folder;
    app.undoCount = app.runs[run].count;
    Open(View::Confirm);
}

// ------------------------------------------------------------------ rules
static wstring EditText(HWND h) {
    if (!h) return L"";
    int n = GetWindowTextLengthW(h);
    wstring s(n + 1, L'\0');
    GetWindowTextW(h, &s[0], n + 1);
    s.resize(n);
    return s;
}
static void ParseRulesNow() {
    fo::RuleParse p = fo::ParseRules(EditText(gRules));
    app.opt.rules = p.rules;
    app.rulesErrors = p.errors;
}
static void SaveRulesAndRescan() {
    RegSetStr(L"Rules", EditText(gRules));
    StartScan();
}

// ------------------------------------------------------------------ updates
static wstring UpdateDir() {
    wstring dir = HistoryDir();
    if (dir.empty()) return L"";
    dir = dir.substr(0, dir.find_last_of(L'\\')) + L"\\update";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}
// Looks for a newer release on GitHub. Runs in the background; offline or blocked networks simply end quietly.
static void StartUpdateCheck(bool manual) {
    if (app.upd != App::Upd::Idle) return;
    wstring repo = UPDATE_REPO;
    if (repo.empty()) {
        if (manual) Message(L"Updates are not set up", L"This build was not made from a GitHub release, so it cannot check for updates. Install the version from the project's Releases page.");
        return;
    }
    app.upd = App::Upd::Checking;
    HWND hwnd = app.hwnd;
    wstring dir = UpdateDir();
    std::thread([hwnd, repo, dir, manual] {
        auto post = [&](int kind, wstring text, wstring path = L"") { PostMessageW(hwnd, WM_UPDATE, 0, (LPARAM) new UpdMsg{ kind, manual, text, path }); };
        up::Info info = up::Check(repo, APP_VERSION);
        if (!info.ok) { post(1, info.error); return; }
        if (!info.newer) { post(0, APP_VERSION); return; }
        post(2, info.version);
        wstring path, error;
        if (!up::Download(info, repo, dir, path, error)) { post(1, error); return; }
        post(3, info.version, path);
    }).detach();
    Redraw();
}
static void LaunchInstaller() {
    if (app.updPath.empty() || app.ending) return;
    wstring cmd = L"\"" + app.updPath + L"\" /S /UPDATE" + (app.relaunch ? L" /RESTART" : L"");
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, FALSE, DETACHED_PROCESS | CREATE_NEW_PROCESS_GROUP, nullptr, nullptr, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
}

// ------------------------------------------------------------------ feedback
static void SaveDraft() { if (gEdit) RegSetStr(L"FeedbackDraft", EditText(gEdit)); }
static wstring WindowsText() {
    OSVERSIONINFOW vi{};
    vi.dwOSVersionInfoSize = sizeof vi;
    using Fn = LONG(WINAPI*)(OSVERSIONINFOW*);
    HMODULE nt = GetModuleHandleW(L"ntdll.dll");
    Fn fn = nt ? (Fn)(void*)GetProcAddress(nt, "RtlGetVersion") : nullptr;
    if (fn) fn(&vi);
    wstring name = vi.dwMajorVersion >= 10 ? (vi.dwBuildNumber >= 22000 ? L"Windows 11" : L"Windows 10")
                                           : L"Windows " + std::to_wstring(vi.dwMajorVersion) + L"." + std::to_wstring(vi.dwMinorVersion);
    return name + L" (build " + std::to_wstring(vi.dwBuildNumber) + L"), 64-bit";
}
static fb::Env BuildEnv() {
    fb::Env e;
    e.version = APP_VERSION;
    e.windows = WindowsText();
    e.dark = app.dark;
    e.byMonth = app.opt.byMonth;
    e.shortcuts = app.opt.includeShortcuts;
    if (app.hasRun) {
        e.moved = app.result.moved;
        e.skipped = app.result.skipped;
        e.failed = app.result.failed;
        for (const auto& en : app.result.entries)
            if (en.status == fo::Status::Failed) e.problems.push_back(en.detail);   // reasons only; file names are never included
    }
    return e;
}
static bool CopyToClipboard(const wstring& text) {
    wstring t;
    for (wchar_t c : text) { if (c == L'\n') t += L'\r'; t += c; }
    if (!OpenClipboard(app.hwnd)) return false;
    EmptyClipboard();
    bool ok = false;
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, (t.size() + 1) * sizeof(wchar_t));
    if (h) {
        if (void* p = GlobalLock(h)) {
            memcpy(p, t.c_str(), (t.size() + 1) * sizeof(wchar_t));
            GlobalUnlock(h);
            ok = SetClipboardData(CF_UNICODETEXT, h) != nullptr;
        }
        if (!ok) GlobalFree(h);
    }
    CloseClipboard();
    return ok;
}
static bool OpenUrl(const wstring& url) {
    return (INT_PTR)ShellExecuteW(app.hwnd, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL) > 32;
}
static bool CanSend() { return fb::Clean(EditText(gEdit)).size() >= 5; }
static void OpenFeedback(int type) {
    if (type >= 0) app.fbType = type;
    Open(View::Feedback);
}
// The report is always copied first, so it survives a closed browser, a long text or a lost connection.
static void SendReport(bool email) {
    wstring msg = fb::Clean(EditText(gEdit));
    if (msg.size() < 5) return;
    wstring diag = app.fbDiag ? fb::Diagnostics(BuildEnv()) : L"";
    CopyToClipboard(fb::FullReport(app.fbType, msg, diag));
    wstring repo = UPDATE_REPO, mail = FEEDBACK_EMAIL;
    bool cut = false;
    wstring url = email ? fb::MailtoUrl(mail, app.fbType, msg, diag, cut) : repo.empty() ? L"" : fb::IssueUrl(repo, app.fbType, msg, diag, cut);
    app.sentUrl = url;
    app.sentCut = cut;
    app.sentKind = url.empty() ? 3 : OpenUrl(url) ? (email ? 1 : 0) : 2;
    if (app.sentKind <= 1) {   // handed over: the draft is no longer needed
        SetWindowTextW(gEdit, L"");
        RegSetStr(L"FeedbackDraft", L"");
    }
    Open(View::Sent);
}

// ------------------------------------------------------------------ actions
static void ApplyTheme() {
    EvalTheme();
    RegSet(L"ThemeMode", app.themeMode);
    SendMessageW(app.hwnd, WM_TITLEBAR, 0, 0);
    Redraw();
}
static void Act(Id id, int arg = 0) {
    int idx = arg - 1;
    switch (id) {
    case NavOrganize: GoPage(Page::Organize); break;
    case NavRules: GoPage(Page::Rules); break;
    case NavHistory: GoPage(Page::History); break;
    case NavSettings: GoPage(Page::Settings); break;
    case BtnSelect: PickFolder(); break;
    case BtnQuick: if (idx >= 0 && idx < (int)app.quick.size()) SetFolder(app.quick[idx].path); break;
    case BtnRefresh: StartScan(); break;
    case BtnOpen: ShellExecuteW(app.hwnd, L"explore", app.folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL); break;
    case ChkShortcuts: app.opt.includeShortcuts = !app.opt.includeShortcuts; RegSet(L"Shortcuts", app.opt.includeShortcuts); StartScan(); break;
    case ChkMonth: app.opt.byMonth = !app.opt.byMonth; RegSet(L"ByMonth", app.opt.byMonth); StartScan(); break;
    case ChkAutoUpdate: RegSet(L"AutoUpdate", RegGet(kRegKey, L"AutoUpdate", 1) ? 0 : 1); break;
    case BtnTile:
        if (idx == kCustom && Sum().count[kCustom] == 0) { GoPage(Page::Rules); break; }   // no matches yet: go and write some rules
        app.rvFilter = idx == kCustom ? 12 : idx + 1; app.undoMode = false; Open(View::Review); break;
    case BtnOrganize: app.rvFilter = 0; app.undoMode = false; Open(View::Review); break;
    case BtnBack: Open(View::Main); break;
    case BtnFilter: app.rvFilter = idx; app.scroll[0] = 0; break;
    case RowCheck: if (idx >= 0 && idx < (int)app.excl.size()) app.excl[idx] = !app.excl[idx]; break;
    case BtnSelAll: case BtnSelNone:
        for (int i : VisibleItems(app.rvFilter)) if (i < (int)app.excl.size()) app.excl[i] = id == BtnSelNone;
        break;
    case BtnMove: app.undoMode = false; StartWork(); break;
    case BtnUndo: PrepareUndo(LastUndoable()); break;
    case BtnHistUndo: PrepareUndo(idx); break;
    case BtnHistOpen: if (idx >= 0 && idx < (int)app.runs.size()) ShellExecuteW(app.hwnd, L"explore", app.runs[idx].folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL); break;
    case ThemeSys: app.themeMode = 0; ApplyTheme(); break;
    case ThemeLight: app.themeMode = 1; ApplyTheme(); break;
    case ThemeDark: app.themeMode = 2; ApplyTheme(); break;
    case BtnAccent: if (idx >= 0 && idx < 6) { app.accent = idx; RegSet(L"Accent", idx); } break;
    case BtnRepo: if (wstring(UPDATE_REPO).size()) OpenUrl(wstring(L"https://github.com/") + UPDATE_REPO); break;
    case BtnUpdate:
        if (app.upd == App::Upd::Ready) { app.relaunch = true; PostMessageW(app.hwnd, WM_CLOSE, 0, 0); }   // installs after the window closes
        else StartUpdateCheck(true);
        break;
    case BtnCancel: SaveDraft(); Open(app.under); break;
    case BtnConfirm: StartWork(); break;
    case BtnStop: app.cancel = true; break;
    case BtnDone: Open(View::Main); RefreshRuns(); StartScan(); break;
    case BtnFeedback: OpenFeedback(-1); break;
    case BtnReport: OpenFeedback(fb::Bug); break;
    case BtnType0: case BtnType1: case BtnType2: case BtnType3: app.fbType = id - BtnType0; break;
    case ChkDiag: app.fbDiag = !app.fbDiag; RegSet(L"FeedbackDiag", app.fbDiag); break;
    case BtnSend: SendReport(false); break;
    case BtnEmail: SendReport(true); break;
    case BtnCopy:
        if (CanSend()) {
            CopyToClipboard(fb::FullReport(app.fbType, EditText(gEdit), app.fbDiag ? fb::Diagnostics(BuildEnv()) : L""));
            app.copiedUntil = GetTickCount64() + 2000;
            Animate();
        }
        break;
    case BtnIssues: if (wstring(UPDATE_REPO).size()) OpenUrl(fb::IssuesListUrl(UPDATE_REPO)); break;
    case BtnReopen: if (!app.sentUrl.empty()) OpenUrl(app.sentUrl); break;
    default: break;
    }
    Redraw();
}

// ------------------------------------------------------------------ drawing primitives
static void RoundPath(GraphicsPath& p, RectF r, float rad) {
    rad = std::min(rad, std::min(r.Width, r.Height) / 2);
    float d = rad * 2;
    p.AddArc(r.X, r.Y, d, d, 180, 90);
    p.AddArc(r.X + r.Width - d, r.Y, d, d, 270, 90);
    p.AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0, 90);
    p.AddArc(r.X, r.Y + r.Height - d, d, d, 90, 90);
    p.CloseFigure();
}
static void Fill(Graphics& g, RectF r, float rad, Color c) {
    GraphicsPath p;
    RoundPath(p, r, rad);
    SolidBrush b(c);
    g.FillPath(&b, &p);
}
static void Stroke(Graphics& g, RectF r, float rad, Color c, float w = 1) {
    GraphicsPath p;
    RoundPath(p, r, rad);
    Pen pen(c, w);
    g.DrawPath(&pen, &p);
}
static void Card(Graphics& g, RectF r) { Fill(g, r, 10, T().card); Stroke(g, r, 10, T().border); }
static Color Alpha(Color c, BYTE a) { return Color(a, c.GetR(), c.GetG(), c.GetB()); }

enum Align { Left, Center, Right };
static void Text(Graphics& g, const wstring& s, RectF r, float px, Color c, bool bold = false, Align al = Left,
                 StringTrimming trim = StringTrimmingEllipsisCharacter, bool wrap = false) {
    FontFamily segoe(L"Segoe UI");
    const FontFamily* fam = segoe.IsAvailable() ? &segoe : FontFamily::GenericSansSerif();
    Font font(fam, px, bold ? FontStyleBold : FontStyleRegular, UnitPixel);
    StringFormat f;
    f.SetAlignment(al == Left ? StringAlignmentNear : al == Center ? StringAlignmentCenter : StringAlignmentFar);
    f.SetLineAlignment(wrap ? StringAlignmentNear : StringAlignmentCenter);
    f.SetTrimming(trim);
    f.SetFormatFlags(wrap ? 0 : StringFormatFlagsNoWrap);
    f.SetHotkeyPrefix(HotkeyPrefixNone);
    SolidBrush b(c);
    g.DrawString(s.c_str(), -1, &font, r, &f, &b);
}
static float TextW(Graphics& g, const wstring& s, float px, bool bold = false) {
    FontFamily segoe(L"Segoe UI");
    const FontFamily* fam = segoe.IsAvailable() ? &segoe : FontFamily::GenericSansSerif();
    Font font(fam, px, bold ? FontStyleBold : FontStyleRegular, UnitPixel);
    RectF box;
    g.MeasureString(s.c_str(), -1, &font, PointF(0, 0), StringFormat::GenericTypographic(), &box);
    return box.Width;
}

static bool IsFocus(Id id, int arg) { return app.focus == id && app.focusArg == arg; }
static float Hv(Id id, int arg) {   // hover amount: animated for single buttons, instant for list items
    if (arg) return (app.hot == id && app.hotArg == arg) ? 1.0f : 0.0f;
    return app.hover[id];
}
static bool Pressing(Id id, int arg) { return app.pressed == id && app.pressedArg == arg && app.hot == id && app.hotArg == arg; }
static void FocusRing(Graphics& g, RectF r, float rad) { Stroke(g, RectF(r.X - 3, r.Y - 3, r.Width + 6, r.Height + 6), rad + 2, T().text, 1.5f); }
static void AddHit(Id id, RectF r, bool enabled, int arg = 0) { app.hits.push_back({ id, r, enabled, arg }); }

static void Button(Graphics& g, Id id, RectF r, const wstring& label, bool primary, bool enabled = true, int arg = 0) {
    Theme t = T();
    float h = enabled ? Hv(id, arg) : 0;
    Color fill = primary ? Mix(t.accent, t.accentHot, h) : Mix(t.card, t.hotFill, h);
    Color fg = primary ? t.onAccent : t.text;
    if (!enabled) { fill = primary ? Alpha(t.muted, 50) : Mix(t.card, t.track, 0.5f); fg = Alpha(t.muted, 190); }
    if (enabled && Pressing(id, arg)) fill = Mix(fill, t.bg, 0.2f);
    Fill(g, r, 8, fill);
    if (primary && enabled) Stroke(g, r, 8, fill);   // smooths the corner edge
    if (!primary && enabled) Stroke(g, r, 8, t.border);
    if (IsFocus(id, arg)) FocusRing(g, r, 8);
    Text(g, label, r, 14, fg, primary, Center);
    AddHit(id, r, enabled, arg);
}
static void LinkText(Graphics& g, Id id, RectF r, const wstring& s, bool enabled, int arg = 0) {
    Theme t = T();
    Text(g, s, r, 13, enabled ? Mix(t.accent, t.accentHot, Hv(id, arg)) : t.muted, false, Left);
    if (IsFocus(id, arg)) FocusRing(g, r, 4);
    AddHit(id, r, enabled, arg);
}
static void Toggle(Graphics& g, Id id, RectF row, const wstring& label, bool on) {
    Theme t = T();
    float h = Hv(id, 0);
    RectF sw(row.X, row.Y + (row.Height - 22) / 2, 40, 22);
    Fill(g, sw, 11, on ? Mix(t.accent, t.accentHot, h) : Mix(t.track, t.muted, 0.25f + 0.2f * h));
    float kx = on ? sw.X + 20 : sw.X + 2;
    SolidBrush knob(on ? t.onAccent : t.card);
    g.FillEllipse(&knob, kx, sw.Y + 2, 18.0f, 18.0f);
    if (IsFocus(id, 0)) FocusRing(g, sw, 11);
    Text(g, label, RectF(sw.X + 50, row.Y, row.Width - 50, row.Height), 14, t.text);
    AddHit(id, row, true);
}
static void Check(Graphics& g, RectF cb, bool on, bool focus) {
    Theme t = T();
    if (on) {
        Fill(g, cb, 5, t.accent);
        Pen tick(t.onAccent, 2);
        PointF pts[] = { { cb.X + cb.Width * 0.24f, cb.Y + cb.Height * 0.5f }, { cb.X + cb.Width * 0.43f, cb.Y + cb.Height * 0.7f }, { cb.X + cb.Width * 0.77f, cb.Y + cb.Height * 0.3f } };
        g.DrawLines(&tick, pts, 3);
    } else Stroke(g, cb, 5, Mix(t.muted, t.card, 0.2f), 1.5f);
    if (focus) FocusRing(g, cb, 5);
}

// small vector icons, drawn in a 24x24 box. 0..10 categories, 11 custom rules, 20.. navigation and misc
static void Icon(Graphics& g, int cat, float x, float y, Color c, float scale = 1.0f) {
    GraphicsState st = g.Save();
    g.TranslateTransform(x, y);
    g.ScaleTransform(scale, scale);
    x = 0; y = 0;
    Pen p(c, 1.7f);
    p.SetLineCap(LineCapRound, LineCapRound, DashCapRound);
    p.SetLineJoin(LineJoinRound);
    SolidBrush b(c);
    auto L = [&](float x1, float y1, float x2, float y2) { g.DrawLine(&p, x + x1, y + y1, x + x2, y + y2); };
    auto Box = [&](float l, float t, float w, float h, float rad) { GraphicsPath path; RoundPath(path, RectF(x + l, y + t, w, h), rad); g.DrawPath(&p, &path); };
    auto Pg = [&] { L(6, 3, 14, 3); L(14, 3, 19, 8); L(19, 8, 19, 21); L(19, 21, 6, 21); L(6, 21, 6, 3); };
    switch (cat) {
    case fo::Images: Box(3, 4, 18, 16, 3); g.FillEllipse(&b, x + 7, y + 8, 3.5f, 3.5f); L(5, 18, 11, 13); L(11, 13, 14, 16); L(14, 16, 17, 12); L(17, 12, 21, 16); break;
    case fo::Videos: { Box(3, 5, 18, 14, 3); PointF tri[] = { {x + 10, y + 9}, {x + 15.5f, y + 12}, {x + 10, y + 15} }; g.FillPolygon(&b, tri, 3); break; }
    case fo::Music: L(9, 17, 9, 5); L(9, 5, 19, 3); L(19, 3, 19, 15); g.FillEllipse(&b, x + 4, y + 15, 5.5f, 4.5f); g.FillEllipse(&b, x + 14, y + 13, 5.5f, 4.5f); break;
    case fo::Documents: Pg(); L(9, 12, 16, 12); L(9, 16, 16, 16); break;
    case fo::Software: Box(3, 3, 7.5f, 7.5f, 1.5f); Box(13.5f, 3, 7.5f, 7.5f, 1.5f); Box(3, 13.5f, 7.5f, 7.5f, 1.5f); Box(13.5f, 13.5f, 7.5f, 7.5f, 1.5f); break;
    case fo::Archives: Box(3, 4, 18, 5, 1.5f); L(5, 9, 5, 20); L(5, 20, 19, 20); L(19, 20, 19, 9); L(10, 13, 14, 13); break;
    case fo::WebFiles: g.DrawEllipse(&p, x + 3, y + 3, 18.f, 18.f); g.DrawEllipse(&p, x + 8, y + 3, 8.f, 18.f); L(3, 12, 21, 12); break;
    case fo::Code: L(8, 7, 3, 12); L(3, 12, 8, 17); L(16, 7, 21, 12); L(21, 12, 16, 17); L(14, 5, 10, 19); break;
    case fo::Fonts: L(4, 20, 11, 4); L(11, 4, 13, 4); L(13, 4, 20, 20); L(7, 14, 17, 14); break;
    case fo::Design: L(4, 20, 6, 14); L(6, 14, 16, 4); L(16, 4, 20, 8); L(20, 8, 10, 18); L(10, 18, 4, 20); L(13, 7, 17, 11); break;
    case kCustom: L(4, 7, 20, 7); L(4, 12, 20, 12); L(4, 17, 20, 17); g.FillEllipse(&b, x + 7, y + 4.5f, 5.0f, 5.0f); g.FillEllipse(&b, x + 14, y + 9.5f, 5.0f, 5.0f); g.FillEllipse(&b, x + 6, y + 14.5f, 5.0f, 5.0f); break;
    case 20: /* organize */ Box(3, 5, 18, 15, 3); L(3, 9, 21, 9); L(8, 14, 16, 14); break;
    case 21: /* rules */ L(4, 7, 20, 7); L(4, 17, 20, 17); g.FillEllipse(&b, x + 14, y + 4.5f, 5.0f, 5.0f); g.FillEllipse(&b, x + 5, y + 14.5f, 5.0f, 5.0f); break;
    case 22: /* history */ g.DrawEllipse(&p, x + 3, y + 3, 18.f, 18.f); L(12, 7, 12, 12); L(12, 12, 16, 14.5f); break;
    case 23: /* settings */ g.DrawEllipse(&p, x + 8, y + 8, 8.f, 8.f); for (int i = 0; i < 8; ++i) { float a = i * 3.14159f / 4; L(12 + 6.5f * cosf(a), 12 + 6.5f * sinf(a), 12 + 9.5f * cosf(a), 12 + 9.5f * sinf(a)); } break;
    case 24: /* feedback */ Box(3, 4, 18, 13, 3); L(8, 17, 7, 21); L(7, 21, 12, 17); break;
    case 25: /* download */ L(12, 4, 12, 15); L(7, 11, 12, 16); L(12, 16, 17, 11); L(5, 20, 19, 20); break;
    case 26: /* refresh */ g.DrawArc(&p, x + 4, y + 4, 16.f, 16.f, 40.0f, 280.0f); L(17.5f, 2.5f, 18.5f, 7.5f); L(18.5f, 7.5f, 13.5f, 7.5f); break;
    case 27: /* back */ L(19, 12, 5, 12); L(11, 6, 5, 12); L(5, 12, 11, 18); break;
    case 28: /* undo */ L(4, 10, 14, 10); L(4, 10, 8, 6); L(4, 10, 8, 14); L(14, 10, 17, 10); g.DrawArc(&p, x + 8, y + 10, 11.f, 8.f, -90.0f, 180.0f); L(14, 18, 8, 18); break;
    case 29: /* folder open */ L(3, 7, 10, 7); L(10, 7, 12, 9); L(12, 9, 21, 9); L(21, 9, 21, 19); L(21, 19, 3, 19); L(3, 19, 3, 7); break;
    default: Pg(); g.FillEllipse(&b, x + 8.5f, y + 13, 2.2f, 2.2f); g.FillEllipse(&b, x + 11.5f, y + 13, 2.2f, 2.2f); g.FillEllipse(&b, x + 14.5f, y + 13, 2.2f, 2.2f); break;
    }
    g.Restore(st);
}
static void FolderIcon(Graphics& g, float x, float y, float s, Color c) {
    Fill(g, RectF(x, y + 2 * s, 11 * s, 8 * s), 2 * s, c);
    Fill(g, RectF(x, y + 5 * s, 24 * s, 16 * s), 2.5f * s, c);
}
static void PageTitle(Graphics& g, float cx, float cw, const wstring& title, const wstring& sub) {
    Theme t = T();
    Text(g, title, RectF(cx, 22, cw, 36), 28, t.text, true);
    Text(g, sub, RectF(cx, 58, cw, 20), 13.5f, t.muted);
}
static void ClipTo(Graphics& g, RectF r) { g.SetClip(r); }
static void Scrollbar(Graphics& g, RectF list, int pos, int maxScroll, float content) {
    if (maxScroll <= 0) return;
    Theme t = T();
    float th = std::max(28.0f, list.Height * list.Height / content);
    Fill(g, RectF(list.X + list.Width - 8, list.Y + 4 + (list.Height - 8 - th) * pos / maxScroll, 4, th), 2, Alpha(t.muted, 150));
}

// ------------------------------------------------------------------ geometry shared by drawing and the real edit controls
struct FbGeometry { RectF dlg, box, edit; };
static FbGeometry FbGeom(float W, float H, float ease) {
    float mw = 560, mh = std::min(540.0f, H - 40);
    FbGeometry f;
    f.dlg = RectF((W - mw) / 2, (H - mh) / 2 + (1 - ease) * 18, mw, mh);
    f.box = RectF(f.dlg.X + 28, f.dlg.Y + 22 + 150, mw - 56, 150);
    f.edit = RectF(f.box.X + 8, f.box.Y + 8, f.box.Width - 16, f.box.Height - 16);
    return f;
}
struct RulesGeometry { RectF card, edit, help; };
static RulesGeometry RulesGeom(float W, float H) {
    float cx = kSide + 28, cw = W - cx - 28;
    float helpH = 176;
    RulesGeometry r;
    r.help = RectF(cx, H - 28 - helpH, cw, helpH);
    r.card = RectF(cx, 92, cw, std::max(170.0f, r.help.Y - 16 - 92));
    r.edit = RectF(cx + 14, r.card.Y + 44, cw - 28, r.card.Height - 44 - 54);
    return r;
}
static RectF gList[3];   // scroll areas: review, history, summary

// ------------------------------------------------------------------ pages
static void NavItem(Graphics& g, Id id, int icon, const wchar_t* label, float y, bool selected) {
    Theme t = T();
    RectF r(12, y, kSide - 24, 40);
    float h = Hv(id, 0);
    if (selected) Fill(g, r, 8, Alpha(t.accent, app.dark ? 46 : 30));
    else if (h > 0.01f) Fill(g, r, 8, Alpha(t.hotFill, (BYTE)(255 * h)));
    if (selected) Fill(g, RectF(r.X, r.Y + 9, 3.5f, 22), 2, t.accent);
    Icon(g, icon, r.X + 14, r.Y + 8, selected ? t.accent : t.muted, 1.0f);
    Text(g, label, RectF(r.X + 48, r.Y, r.Width - 52, r.Height), 14.5f, selected ? t.text : Mix(t.muted, t.text, 0.5f + 0.5f * h), selected);
    if (IsFocus(id, 0)) FocusRing(g, r, 8);
    AddHit(id, r, true);
}
static void DrawSidebar(Graphics& g, float W, float H) {
    (void)W;
    Theme t = T();
    SolidBrush side(t.side);
    g.FillRectangle(&side, 0.0f, 0.0f, kSide, H);
    Pen line(t.border, 1);
    g.DrawLine(&line, kSide, 0.0f, kSide, H);
    Fill(g, RectF(20, 22, 38, 38), 10, t.accent);
    FolderIcon(g, 27, 28, 0.85f, t.onAccent);
    Text(g, L"File Organizer", RectF(68, 20, kSide - 72, 24), 15, t.text, true);
    Text(g, L"Version " + wstring(APP_VERSION), RectF(68, 40, kSide - 72, 20), 12, t.muted);
    View base = IsModal(app.view) ? app.under : app.view;
    NavItem(g, NavOrganize, 20, L"Organize", 92, app.page == Page::Organize);
    NavItem(g, NavRules, 21, L"Custom rules", 136, app.page == Page::Rules && base == View::Main);
    NavItem(g, NavHistory, 22, L"History", 180, app.page == Page::History && base == View::Main);
    NavItem(g, NavSettings, 23, L"Settings", 224, app.page == Page::Settings && base == View::Main);

    RectF fb(12, H - 100, kSide - 24, 38);
    float fh = Hv(BtnFeedback, 0);
    if (fh > 0.01f) Fill(g, fb, 8, Alpha(t.hotFill, (BYTE)(255 * fh)));
    Icon(g, 24, fb.X + 14, fb.Y + 7, t.muted, 1.0f);
    Text(g, L"Send feedback", RectF(fb.X + 48, fb.Y, fb.Width - 52, fb.Height), 14, t.text);
    if (IsFocus(BtnFeedback, 0)) FocusRing(g, fb, 8);
    AddHit(BtnFeedback, fb, true);

    wstring label = L"Check for updates";
    bool en = true, primary = false;
    if (app.upd == App::Upd::Checking) { label = L"Checking\x2026"; en = false; }
    else if (app.upd == App::Upd::Downloading) { label = L"Downloading " + app.updVersion; en = false; }
    else if (app.upd == App::Upd::Ready) { label = L"Install update " + app.updVersion; primary = true; }
    Button(g, BtnUpdate, RectF(16, H - 54, kSide - 32, 38), label, primary, en);
}

static RectF Chip(Graphics& g, Id id, int arg, float x, float y, const wstring& label, bool selected) {
    Theme t = T();
    float w = TextW(g, label, 13.5f, selected) + 28;
    RectF r(x, y, w, 32);
    float h = Hv(id, arg);
    Fill(g, r, 16, selected ? t.accent : Mix(t.card, t.hotFill, h));
    if (!selected) Stroke(g, r, 16, t.border); else Stroke(g, r, 16, t.accent);
    if (IsFocus(id, arg)) FocusRing(g, r, 16);
    Text(g, label, r, 13.5f, selected ? t.onAccent : t.text, selected, Center);
    AddHit(id, r, true, arg);
    return r;
}

static void DrawOrganize(Graphics& g, float W, float H) {
    Theme t = T();
    float cx = kSide + 28, cw = W - cx - 28;
    Totals s = Sum();
    PageTitle(g, cx, cw, L"Organize", L"Sort a folder into tidy category folders. Nothing is ever deleted or overwritten.");

    // folder card
    RectF fc(cx, 92, cw, 128);
    Card(g, fc);
    bool has = !app.folder.empty();
    Fill(g, RectF(fc.X + 16, fc.Y + 16, 44, 44), 12, Alpha(t.accent, app.dark ? 50 : 30));
    FolderIcon(g, fc.X + 25, fc.Y + 24, 0.85f, t.accent);
    float bx = fc.X + fc.Width - 16;
    float w1 = 138, w2 = 86, w3 = 78;
    float textW = bx - (w1 + w2 + w3 + 16) - (fc.X + 74) - 8;
    Text(g, has ? app.folder : L"No folder selected", RectF(fc.X + 74, fc.Y + 16, textW, 24), 15, has ? t.text : t.muted, true, Left, StringTrimmingEllipsisPath);
    wstring sub;
    Color subc = t.muted;
    if (!has) sub = L"Click Select folder, pick a quick folder below, or drag a folder here.";
    else if (app.scanning) sub = L"Scanning\x2026";
    else if (!app.scan.error.empty()) { sub = app.scan.error; subc = t.bad; }
    else sub = Files(s.files) + L" \x00B7 " + HumanSize(s.bytes) + (app.scan.folders ? L" \x00B7 " + Num(app.scan.folders) + (app.scan.folders == 1 ? L" subfolder is left alone" : L" subfolders are left alone") : L"");
    Text(g, sub, RectF(fc.X + 74, fc.Y + 40, textW, 22), 13, subc, false, Left, StringTrimmingEllipsisCharacter);
    Button(g, BtnSelect, RectF(bx - w1 - w2 - w3 - 16, fc.Y + 20, w1, 38), L"Select folder", true);
    Button(g, BtnRefresh, RectF(bx - w2 - w3 - 8, fc.Y + 20, w2, 38), L"Rescan", false, has && !app.scanning);
    Button(g, BtnOpen, RectF(bx - w3, fc.Y + 20, w3, 38), L"Open", false, has);
    Pen sep(t.border, 1);
    g.DrawLine(&sep, fc.X + 16, fc.Y + 76, fc.X + fc.Width - 16, fc.Y + 76);
    float half = (fc.Width - 32) / 2;
    Toggle(g, ChkShortcuts, RectF(fc.X + 16, fc.Y + 84, half - 10, 34), L"Include shortcuts (.lnk, .url)", app.opt.includeShortcuts);
    Toggle(g, ChkMonth, RectF(fc.X + 16 + half, fc.Y + 84, half - 10, 34), L"Sort into month folders", app.opt.byMonth);

    // quick folders
    float qy = 236;
    Text(g, L"Quick pick", RectF(cx, qy, 90, 32), 13, t.muted, true);
    float qx = cx + 92;
    for (size_t i = 0; i < app.quick.size(); ++i) {
        bool sel = _wcsicmp(app.quick[i].path.c_str(), app.folder.c_str()) == 0;
        RectF r = Chip(g, BtnQuick, (int)i + 1, qx, qy, app.quick[i].name, sel);
        qx = r.X + r.Width + 8;
    }

    // statistics
    float sy = 284, gap = 12, sw = (cw - 3 * gap) / 4;
    struct Stat { const wchar_t* label; wstring value; Color col; } stats[] = {
        { L"Files found", Num(s.files), t.text }, { L"Ready to organize", Num(s.move), t.accent },
        { L"Staying put", Num(s.skip), t.muted }, { L"Total size", HumanSize(s.bytes), t.text } };
    for (int i = 0; i < 4; ++i) {
        RectF r(cx + i * (sw + gap), sy, sw, 74);
        Card(g, r);
        Text(g, stats[i].value, RectF(r.X + 16, r.Y + 10, r.Width - 24, 34), 24, stats[i].col, true);
        Text(g, stats[i].label, RectF(r.X + 16, r.Y + 44, r.Width - 24, 20), 12.5f, t.muted);
    }

    // category tiles
    float ty = 372, barY = H - 76;
    float avail = barY - ty - 10;
    float th = std::min(78.0f, std::max(56.0f, (avail - 20) / 3));
    float tw = (cw - 3 * gap) / 4;
    for (int i = 0; i < 12; ++i) {
        RectF r(cx + (i % 4) * (tw + gap), ty + (i / 4) * (th + 10), tw, th);
        size_t n = s.count[i];
        bool custom = i == kCustom;
        bool enabled = n > 0 || custom;
        float h = Hv(BtnTile, i + 1);
        Color base = Rgb(kCatColor[i]);
        Fill(g, r, 10, Mix(t.card, t.hotFill, enabled ? h : 0));
        Stroke(g, r, 10, enabled && h > 0.5f ? Alpha(base, 160) : t.border);
        if (IsFocus(BtnTile, i + 1)) FocusRing(g, r, 10);
        float is = std::min(38.0f, th - 20);
        RectF ib(r.X + 14, r.Y + (th - is) / 2, is, is);
        Fill(g, ib, 10, Alpha(base, n ? (app.dark ? 60 : 38) : 22));
        Icon(g, i, ib.X + (is - 22) / 2, ib.Y + (is - 22) / 2, n ? base : Alpha(t.muted, 150), 22.0f / 24);
        float tx = ib.X + is + 12;
        const wchar_t* name = custom ? L"Custom rules" : fo::CategoryName(i);
        Text(g, name, RectF(tx, r.Y + th / 2 - 22, r.Width - (tx - r.X) - 8, 22), 14, n || custom ? t.text : t.muted, true);
        wstring line = n ? Files(n) + L" \x00B7 " + HumanSize(s.size[i]) : custom ? (app.opt.rules.empty() ? L"Add rules" : L"No matches") : L"Empty";
        Text(g, line, RectF(tx, r.Y + th / 2, r.Width - (tx - r.X) - 8, 20), 12.5f, t.muted);
        AddHit(BtnTile, r, enabled, i + 1);
    }

    // bottom bar
    SolidBrush bar(Mix(t.bg, t.side, 0.6f));
    g.FillRectangle(&bar, kSide + 1, barY, W - kSide - 1, H - barY);
    Pen bl(t.border, 1);
    g.DrawLine(&bl, kSide + 1, barY, W, barY);
    int last = LastUndoable();
    Button(g, BtnUndo, RectF(cx, barY + 17, 150, 42), L"Undo last run", false, last >= 0);
    float mx = cx + 164, mw = W - 28 - 190 - mx - 12;
    if (!app.scan.warning.empty()) Text(g, app.scan.warning, RectF(mx, barY + 8, mw, 60), 12.5f, t.warn, true, Left, StringTrimmingEllipsisWord, true);
    else if (has && !app.scanning && s.move == 0 && app.scan.error.empty()) Text(g, L"Nothing to organize here. This folder is already tidy.", RectF(mx, barY, mw, 76), 13, t.muted);
    else if (s.move) Text(g, L"You review every file before anything moves.", RectF(mx, barY, mw, 76), 13, t.muted);
    Button(g, BtnOrganize, RectF(W - 28 - 190, barY + 17, 190, 42), L"Organize now", true, has && !app.scanning && s.move > 0);
}

static void DrawReview(Graphics& g, float W, float H) {
    Theme t = T();
    float cx = kSide + 28, cw = W - cx - 28;
    Totals s = Sum();
    Button(g, BtnBack, RectF(cx, 24, 88, 36), L"Back", false);
    Text(g, L"Review", RectF(cx + 104, 20, cw - 104, 38), 26, t.text, true);
    Text(g, app.folder, RectF(cx + 104, 58, cw - 104, 20), 13, t.muted, false, Left, StringTrimmingEllipsisPath);

    // filter chips (wrap to a second row when needed)
    struct F { int id; wstring label; };
    std::vector<F> fl;
    fl.push_back({ 0, L"All  " + Num(s.move) });
    for (int c = 0; c < fo::CategoryCount; ++c) if (s.count[c]) fl.push_back({ c + 1, wstring(fo::CategoryName(c)) + L"  " + Num(s.count[c]) });
    if (s.count[kCustom]) fl.push_back({ 12, L"Custom rules  " + Num(s.count[kCustom]) });
    if (s.skip) fl.push_back({ 13, L"Staying put  " + Num(s.skip) });
    float x = cx, y = 92;
    for (const auto& f : fl) {
        float w = TextW(g, f.label, 13.5f, true) + 28;
        if (x + w > cx + cw && x > cx) { x = cx; y += 40; }
        RectF r = Chip(g, BtnFilter, f.id + 1, x, y, f.label, app.rvFilter == f.id);
        x = r.X + r.Width + 8;
    }
    float ly = y + 46;
    if (!app.scan.warning.empty() && app.rvFilter != 13) {
        Fill(g, RectF(cx, ly, cw, 42), 8, t.warnBg);
        Text(g, app.scan.warning, RectF(cx + 12, ly + 2, cw - 24, 38), 12.5f, t.warn, true, Left, StringTrimmingEllipsisWord, true);
        ly += 52;
    }
    float barY = H - 76;
    RectF list(cx, ly, cw, barY - 12 - ly);
    gList[0] = list;
    Card(g, list);
    std::vector<int> vis = VisibleItems(app.rvFilter);
    const float rh = 46;
    app.scrollMax[0] = std::max(0, (int)(vis.size() * rh - list.Height + 12));
    app.scroll[0] = std::min(std::max(app.scroll[0], 0), app.scrollMax[0]);
    GraphicsState state = g.Save();
    ClipTo(g, RectF(list.X + 1, list.Y + 1, list.Width - 2, list.Height - 2));
    if (vis.empty()) Text(g, L"No files here.", list, 14, t.muted, false, Center);
    bool stays = app.rvFilter == 13;
    for (size_t k = (size_t)(app.scroll[0] / rh); k < vis.size(); ++k) {
        float ry = list.Y + 6 + k * rh - app.scroll[0];
        if (ry > list.Y + list.Height) break;
        int i = vis[k];
        const auto& it = app.scan.items[i];
        RectF row(list.X + 6, ry, list.Width - 12, rh - 2);
        bool on = !stays && i < (int)app.excl.size() && !app.excl[i];
        if (!stays) {
            float h = Hv(RowCheck, i + 1);
            if (h > 0) Fill(g, row, 8, Alpha(t.hotFill, 200));
            Check(g, RectF(row.X + 10, row.Y + 12, 20, 20), on, IsFocus(RowCheck, i + 1));
        }
        int tile = it.folder.empty() ? it.category : kCustom;
        Icon(g, tile, row.X + 44, row.Y + 10, on || stays ? Rgb(kCatColor[tile]) : Alpha(t.muted, 150), 1.0f);
        float rightW = stays ? 300.0f : 260.0f;
        float nx = row.X + 78;
        Text(g, it.name, RectF(nx, row.Y, row.Width - (nx - row.X) - rightW - 16, row.Height), 14, on || stays ? t.text : t.muted);
        if (stays) {
            Text(g, it.skipReason, RectF(row.X + row.Width - rightW - 12, row.Y, rightW, row.Height), 12.5f, t.muted, false, Right);
        } else {
            Text(g, HumanSize(it.size), RectF(row.X + row.Width - rightW - 12, row.Y, 78, row.Height), 12.5f, t.muted, false, Right);
            Color ac = on ? t.accent : t.muted;
            Pen ap(ac, 1.6f);
            ap.SetLineCap(LineCapRound, LineCapRound, DashCapRound);
            float ax = row.X + row.Width - rightW + 84, ay = row.Y + row.Height / 2;
            g.DrawLine(&ap, ax, ay, ax + 11, ay);
            g.DrawLine(&ap, ax + 7, ay - 4, ax + 11, ay);
            g.DrawLine(&ap, ax + 7, ay + 4, ax + 11, ay);
            Text(g, Destination(it), RectF(ax + 18, row.Y, rightW - 84 - 18, row.Height), 13, ac, false, Left);
            RectF hit = row;
            RectF::Intersect(hit, row, RectF(list.X, list.Y, list.Width, list.Height));
            if (hit.Width > 0 && hit.Height > 0) AddHit(RowCheck, hit, true, i + 1);
        }
    }
    g.Restore(state);
    Scrollbar(g, list, app.scroll[0], app.scrollMax[0], vis.size() * rh + 12);

    // bottom bar
    SolidBrush bar(Mix(t.bg, t.side, 0.6f));
    g.FillRectangle(&bar, kSide + 1, barY, W - kSide - 1, H - barY);
    Pen bl(t.border, 1);
    g.DrawLine(&bl, kSide + 1, barY, W, barY);
    LinkText(g, BtnSelAll, RectF(cx, barY + 26, 70, 24), L"Select all", !stays);
    LinkText(g, BtnSelNone, RectF(cx + 82, barY + 26, 80, 24), L"Select none", !stays);
    Text(g, Num(s.selected) + L" of " + Files(s.move) + L" selected \x00B7 " + HumanSize(s.selectedBytes), RectF(cx + 180, barY, W - 28 - 210 - cx - 190, 76), 13.5f, t.text);
    Button(g, BtnMove, RectF(W - 28 - 200, barY + 17, 200, 42), s.selected ? L"Move " + Files(s.selected) : L"Nothing selected", true, s.selected > 0);
}

static void DrawRules(Graphics& g, float W, float H) {
    Theme t = T();
    float cx = kSide + 28, cw = W - cx - 28;
    PageTitle(g, cx, cw, L"Custom rules", L"Send certain files to a folder of your own. Rules run before the normal categories.");
    RulesGeometry G = RulesGeom(W, H);
    Card(g, G.card);
    Text(g, L"Your rules", RectF(G.card.X + 16, G.card.Y + 8, 200, 32), 14, t.text, true);
    Text(g, Num(app.opt.rules.size()) + (app.opt.rules.size() == 1 ? L" rule active" : L" rules active"), RectF(G.card.X + G.card.Width - 216, G.card.Y + 8, 200, 32), 13, t.muted, false, Right);
    RectF box(G.edit.X - 8, G.edit.Y - 6, G.edit.Width + 16, G.edit.Height + 12);
    Fill(g, box, 8, t.bg);
    Stroke(g, box, 8, t.border);
    float sy = G.card.Y + G.card.Height - 46;
    if (app.rulesErrors.empty()) {
        Text(g, app.opt.rules.empty() ? L"Type one rule per line, for example:  invoice => Invoices" : L"All rules look good. Changes apply a moment after you stop typing.",
             RectF(G.card.X + 16, sy, G.card.Width - 32, 38), 13, t.muted, false, Left, StringTrimmingEllipsisWord, true);
    } else {
        wstring msg = app.rulesErrors[0];
        if (app.rulesErrors.size() > 1) msg += L"   (+" + Num(app.rulesErrors.size() - 1) + L" more)";
        Text(g, msg, RectF(G.card.X + 16, sy, G.card.Width - 32, 38), 13, t.bad, true, Left, StringTrimmingEllipsisWord, true);
    }
    Card(g, G.help);
    Text(g, L"How rules work", RectF(G.help.X + 16, G.help.Y + 10, 300, 26), 14, t.text, true);
    struct Ex { const wchar_t* rule; const wchar_t* what; } ex[] = {
        { L"invoice => Invoices", L"any file with \"invoice\" in its name" },
        { L"*.psd => Photoshop", L"files ending in .psd" },
        { L"screenshot* => Screenshots", L"names that start with \"screenshot\"" },
        { L"# a line starting with # is a note", L"ignored" } };
    for (int i = 0; i < 4; ++i) {
        float y = G.help.Y + 40 + i * 24;
        Text(g, ex[i].rule, RectF(G.help.X + 16, y, 250, 22), 13, t.accent, true);
        Text(g, ex[i].what, RectF(G.help.X + 276, y, G.help.Width - 292, 22), 13, t.muted);
    }
    Text(g, L"The first matching rule wins. Folders are created inside the folder you organize. Existing files are never overwritten.",
         RectF(G.help.X + 16, G.help.Y + 140, G.help.Width - 32, 32), 12.5f, t.muted, false, Left, StringTrimmingEllipsisWord, true);
}

static void DrawHistory(Graphics& g, float W, float H) {
    Theme t = T();
    float cx = kSide + 28, cw = W - cx - 28;
    PageTitle(g, cx, cw, L"History", L"Every run is recorded here. Undo puts files back without overwriting anything.");
    size_t files = 0, undone = 0;
    for (const auto& r : app.runs) { files += r.count; if (r.undone) ++undone; }
    float gap = 12, sw = (cw - 2 * gap) / 3;
    struct Stat { const wchar_t* label; wstring value; } st[] = { { L"Runs", Num(app.runs.size()) }, { L"Files moved", Num(files) }, { L"Runs undone", Num(undone) } };
    for (int i = 0; i < 3; ++i) {
        RectF r(cx + i * (sw + gap), 92, sw, 74);
        Card(g, r);
        Text(g, st[i].value, RectF(r.X + 16, r.Y + 10, r.Width - 24, 34), 24, t.text, true);
        Text(g, st[i].label, RectF(r.X + 16, r.Y + 44, r.Width - 24, 20), 12.5f, t.muted);
    }
    RectF list(cx, 182, cw, H - 28 - 182);
    gList[1] = list;
    Card(g, list);
    const float rh = 66;
    app.scrollMax[1] = std::max(0, (int)(app.runs.size() * rh - list.Height + 12));
    app.scroll[1] = std::min(std::max(app.scroll[1], 0), app.scrollMax[1]);
    GraphicsState state = g.Save();
    ClipTo(g, RectF(list.X + 1, list.Y + 1, list.Width - 2, list.Height - 2));
    if (app.runs.empty()) {
        Text(g, L"No runs yet.", RectF(list.X, list.Y + list.Height / 2 - 30, list.Width, 28), 16, t.text, true, Center);
        Text(g, L"After you organize a folder, the run appears here.", RectF(list.X, list.Y + list.Height / 2, list.Width, 24), 13, t.muted, false, Center);
    }
    for (size_t i = (size_t)(app.scroll[1] / rh); i < app.runs.size(); ++i) {
        float ry = list.Y + 6 + i * rh - app.scroll[1];
        if (ry > list.Y + list.Height) break;
        const auto& r = app.runs[i];
        RectF row(list.X + 6, ry, list.Width - 12, rh - 4);
        Fill(g, RectF(row.X + 8, row.Y + 12, 40, 40), 10, Alpha(r.undone ? t.muted : t.accent, app.dark ? 50 : 30));
        FolderIcon(g, row.X + 16, row.Y + 19, 0.7f, r.undone ? t.muted : t.accent);
        float bw = r.undone ? 100.0f : 160.0f;
        Text(g, r.folder, RectF(row.X + 62, row.Y + 8, row.Width - 62 - bw - 16, 24), 14, t.text, true, Left, StringTrimmingEllipsisPath);
        Text(g, DateText(r.when) + L" \x00B7 " + Files(r.count), RectF(row.X + 62, row.Y + 32, row.Width - 62 - bw - 16, 22), 12.5f, t.muted);
        bool inView = ry + rh > list.Y && ry < list.Y + list.Height;
        if (r.undone) {
            RectF c(row.X + row.Width - 96, row.Y + 18, 88, 28);
            Fill(g, c, 14, Alpha(t.muted, 40));
            Text(g, L"Undone", c, 12.5f, t.muted, true, Center);
        } else if (inView) {
            Button(g, BtnHistUndo, RectF(row.X + row.Width - 160, row.Y + 14, 76, 36), L"Undo", false, true, (int)i + 1);
            Button(g, BtnHistOpen, RectF(row.X + row.Width - 76, row.Y + 14, 68, 36), L"Open", false, true, (int)i + 1);
        }
    }
    g.Restore(state);
    Scrollbar(g, list, app.scroll[1], app.scrollMax[1], app.runs.size() * rh + 12);
}

static void DrawSettings(Graphics& g, float W, float H) {
    (void)H;
    Theme t = T();
    float cx = kSide + 28, cw = W - cx - 28;
    PageTitle(g, cx, cw, L"Settings", L"Make File Organizer look and behave the way you like.");
    // appearance
    RectF a(cx, 92, cw, 176);
    Card(g, a);
    Text(g, L"Appearance", RectF(a.X + 18, a.Y + 12, 300, 26), 15, t.text, true);
    Text(g, L"Theme", RectF(a.X + 18, a.Y + 48, 110, 34), 13.5f, t.muted);
    const wchar_t* names[] = { L"Use Windows setting", L"Light", L"Dark" };
    float sx = a.X + 130;
    for (int i = 0; i < 3; ++i) {
        Id id = (Id)(ThemeSys + i);
        float w = TextW(g, names[i], 13.5f, true) + 32;
        RectF r(sx, a.Y + 48, w, 34);
        bool sel = app.themeMode == i;
        Fill(g, r, 8, sel ? t.accent : Mix(t.card, t.hotFill, Hv(id, 0)));
        if (!sel) Stroke(g, r, 8, t.border);
        if (IsFocus(id, 0)) FocusRing(g, r, 8);
        Text(g, names[i], r, 13.5f, sel ? t.onAccent : t.text, sel, Center);
        AddHit(id, r, true);
        sx += w + 8;
    }
    Text(g, L"Accent colour", RectF(a.X + 18, a.Y + 108, 110, 34), 13.5f, t.muted);
    for (int i = 0; i < 6; ++i) {
        RectF r(a.X + 130 + i * 46, a.Y + 108, 34, 34);
        Color c = Rgb(app.dark ? kAccentDark[i] : kAccentLight[i]);
        SolidBrush b(c);
        g.FillEllipse(&b, r);
        if (app.accent == i) {
            Pen ring(t.text, 2);
            g.DrawEllipse(&ring, RectF(r.X - 4, r.Y - 4, r.Width + 8, r.Height + 8));
            Pen tick(app.dark ? Rgb(0x101010) : Rgb(0xffffff), 2.2f);
            PointF pts[] = { { r.X + 9, r.Y + 17.5f }, { r.X + 14.5f, r.Y + 23 }, { r.X + 25, r.Y + 11 } };
            g.DrawLines(&tick, pts, 3);
        } else if (Hv(BtnAccent, i + 1) > 0) {
            Pen ring(Alpha(c, 160), 2);
            g.DrawEllipse(&ring, RectF(r.X - 3, r.Y - 3, r.Width + 6, r.Height + 6));
        }
        if (IsFocus(BtnAccent, i + 1)) FocusRing(g, r, 17);
        AddHit(BtnAccent, r, true, i + 1);
    }
    // behaviour
    RectF b(cx, 284, cw, 172);
    Card(g, b);
    Text(g, L"Behaviour", RectF(b.X + 18, b.Y + 12, 300, 26), 15, t.text, true);
    Toggle(g, ChkShortcuts, RectF(b.X + 18, b.Y + 48, b.Width - 36, 34), L"Move shortcuts (.lnk, .url) too", app.opt.includeShortcuts);
    Toggle(g, ChkMonth, RectF(b.X + 18, b.Y + 88, b.Width - 36, 34), L"Sort into month folders, like Images\\2026-12", app.opt.byMonth);
    Toggle(g, ChkAutoUpdate, RectF(b.X + 18, b.Y + 128, b.Width - 36, 34), L"Check for updates automatically", RegGet(kRegKey, L"AutoUpdate", 1) != 0);
    // about
    RectF c(cx, 472, cw, 118);
    Card(g, c);
    Text(g, L"About", RectF(c.X + 18, c.Y + 12, 300, 26), 15, t.text, true);
    Text(g, L"File Organizer " + wstring(APP_VERSION) + L"  \x00B7  free and open source (MIT)  \x00B7  works fully offline", RectF(c.X + 18, c.Y + 40, c.Width - 36, 22), 13, t.muted);
    Button(g, BtnUpdate, RectF(c.X + 18, c.Y + 68, 170, 36), app.upd == App::Upd::Ready ? L"Install update " + app.updVersion : L"Check for updates", app.upd == App::Upd::Ready, app.upd == App::Upd::Idle || app.upd == App::Upd::Ready);
    Button(g, BtnFeedback, RectF(c.X + 198, c.Y + 68, 150, 36), L"Send feedback", false);
    Button(g, BtnRepo, RectF(c.X + 358, c.Y + 68, 170, 36), L"Project on GitHub", false, wstring(UPDATE_REPO).size() > 0);
}

static void DrawMain(Graphics& g, float W, float H) {
    View base = IsModal(app.view) ? app.under : app.view;
    DrawSidebar(g, W, H);
    if (base == View::Review) DrawReview(g, W, H);
    else switch (app.page) {
    case Page::Organize: DrawOrganize(g, W, H); break;
    case Page::Rules: DrawRules(g, W, H); break;
    case Page::History: DrawHistory(g, W, H); break;
    case Page::Settings: DrawSettings(g, W, H); break;
    }
}

// ------------------------------------------------------------------ dialogs
static void DrawModal(Graphics& g, float W, float H) {
    Theme t = T();
    float ease = 1 - (1 - app.modal) * (1 - app.modal);
    SolidBrush shade(Color((BYTE)(140 * ease), 0, 0, 0));
    g.FillRectangle(&shade, 0.0f, 0.0f, W, H);
    app.hits.clear();

    float mw = 560;
    float mh = app.view == View::Summary ? std::min(540.0f, H - 40) : app.view == View::Working ? 230 : app.view == View::Message ? 220
             : app.view == View::Feedback ? std::min(540.0f, H - 40) : app.view == View::Sent ? 340 : 270;
    RectF r((W - mw) / 2, (H - mh) / 2 + (1 - ease) * 18, mw, mh);
    Fill(g, r, 14, t.card);
    Stroke(g, r, 14, t.border);
    float x = r.X + 28, iw = mw - 56, y = r.Y + 22, by = r.Y + r.Height - 58;

    if (app.view == View::Message) {
        Text(g, app.messageTitle, RectF(x, y, iw, 30), 19, t.text, true);
        Text(g, app.messageText, RectF(x, y + 44, iw, 90), 14, t.muted, false, Left, StringTrimmingEllipsisWord, true);
        Button(g, BtnCancel, RectF(r.X + mw - 148, by, 120, 36), L"OK", true);
    } else if (app.view == View::Confirm) {
        Text(g, L"Undo this run?", RectF(x, y, iw, 30), 19, t.text, true);
        Text(g, Files(app.undoCount) + L" will be moved back to:", RectF(x, y + 44, iw, 22), 14, t.text);
        Text(g, app.undoFolder, RectF(x, y + 68, iw, 22), 14, t.text, true, Left, StringTrimmingEllipsisPath);
        Text(g, L"Nothing is overwritten: if a name is taken, the file gets a number. Files you changed since are left where they are, and the category folders stay.",
             RectF(x, y + 106, iw, 60), 13, t.muted, false, Left, StringTrimmingEllipsisWord, true);
        Button(g, BtnCancel, RectF(r.X + mw - 292, by, 120, 36), L"Cancel", false);
        Button(g, BtnConfirm, RectF(r.X + mw - 160, by, 132, 36), L"Undo", true);
    } else if (app.view == View::Feedback) {
        FbGeometry G = FbGeom(W, H, ease);
        Text(g, L"Send feedback", RectF(x, y, iw, 30), 19, t.text, true);
        Text(g, L"Found a bug, have an idea, or a question? It reaches the developer as a GitHub issue.", RectF(x, y + 34, iw, 40), 13, t.muted, false, Left, StringTrimmingEllipsisWord, true);
        const wchar_t* names[] = { L"Bug", L"Suggestion", L"Question", L"Other" };
        float cw = (iw - 24) / 4;
        for (int i = 0; i < 4; ++i) {
            Id id = (Id)(BtnType0 + i);
            RectF c(x + i * (cw + 8), y + 84, cw, 34);
            bool sel = app.fbType == i;
            Fill(g, c, 8, sel ? t.accent : Mix(t.card, t.hotFill, Hv(id, 0)));
            if (!sel) Stroke(g, c, 8, t.border);
            if (IsFocus(id, 0)) FocusRing(g, c, 8);
            Text(g, names[i], c, 14, sel ? t.onAccent : t.text, sel, Center);
            AddHit(id, c, true);
        }
        Text(g, L"Your message", RectF(x, y + 126, 200, 20), 12, t.muted, true);
        Text(g, Num(GetWindowTextLengthW(gEdit)) + L" / 4,000", RectF(x + iw - 150, y + 126, 150, 20), 12, t.muted, false, Right);
        Fill(g, G.box, 8, t.bg);
        Stroke(g, G.box, 8, t.border);
        Check(g, RectF(x, y + 318, 18, 18), app.fbDiag, IsFocus(ChkDiag, 0));
        Text(g, L"Include technical details (app and Windows version, settings, counts from the last run). Never file names or folders.",
             RectF(x + 28, y + 314, iw - 28, 40), 12.5f, t.text, false, Left, StringTrimmingEllipsisWord, true);
        AddHit(ChkDiag, RectF(x, y + 312, iw, 44), true);
        Text(g, L"You review the report on GitHub before anything is posted.", RectF(x, y + 362, iw, 20), 12.5f, t.muted);
        bool ok = CanSend();
        LinkText(g, BtnIssues, RectF(x, y + 386, 170, 20), L"Browse existing issues", wstring(UPDATE_REPO).size() > 0);
        if (wstring(FEEDBACK_EMAIL).size()) LinkText(g, BtnEmail, RectF(x + 190, y + 386, 200, 20), L"Send by email instead", ok);
        Button(g, BtnCancel, RectF(r.X + mw - 28 - 170 - 10 - 120 - 10 - 100, by, 100, 36), L"Cancel", false);
        Button(g, BtnCopy, RectF(r.X + mw - 28 - 170 - 10 - 120, by, 120, 36), GetTickCount64() < app.copiedUntil ? L"Copied!" : L"Copy report", false, ok);
        Button(g, BtnSend, RectF(r.X + mw - 28 - 170, by, 170, 36), L"Send on GitHub", true, ok);
        if (!ok) Text(g, L"Write a few words to enable sending.", RectF(x, by - 22, iw, 18), 12, t.muted);
    } else if (app.view == View::Sent) {
        int k = app.sentKind;
        Text(g, k == 0 ? L"Almost done: finish on GitHub" : k == 1 ? L"Almost done: send the email" : k == 2 ? L"Couldn't open your browser" : L"Report copied",
             RectF(x, y, iw, 30), 19, t.text, true);
        std::vector<wstring> steps;
        if (k == 0) {
            steps = { L"Your browser opened a page with the report already filled in.",
                      L"Click the green \"Submit new issue\" button. This needs a free GitHub account.",
                      app.sentCut ? L"Your message was long, so the page may show a shortened version. Press Ctrl+V to paste the full text."
                                  : L"Page looks empty? Click the text box and press Ctrl+V. A copy is on your clipboard." };
        } else if (k == 1) {
            steps = { L"Your email app opened with the report filled in.", L"Press Send there.",
                      L"Nothing opened? Paste the report with Ctrl+V. A copy is on your clipboard." };
        } else if (k == 2) {
            steps = { L"The report is on your clipboard and your draft is kept.", L"Open your browser, go to the project's Issues page on GitHub, click New issue and press Ctrl+V." };
        } else {
            steps = { L"This build is not linked to a GitHub project, so nothing was opened.", L"The report is on your clipboard. Press Ctrl+V to paste it where you want to send it." };
        }
        float sy = y + 52;
        for (size_t i = 0; i < steps.size(); ++i) {
            Fill(g, RectF(x, sy + 2, 24, 24), 12, Alpha(t.accent, app.dark ? 70 : 30));
            Text(g, std::to_wstring(i + 1), RectF(x, sy + 2, 24, 24), 13, t.accent, true, Center);
            Text(g, steps[i], RectF(x + 36, sy, iw - 36, 44), 13.5f, t.text, false, Left, StringTrimmingEllipsisWord, true);
            sy += 56;
        }
        if (k <= 1) Button(g, BtnReopen, RectF(r.X + mw - 28 - 132 - 10 - 130, by, 130, 36), k == 0 ? L"Open page again" : L"Open email again", false);
        Button(g, BtnCancel, RectF(r.X + mw - 28 - 132, by, 132, 36), L"Close", true);
    } else if (app.view == View::Working) {
        size_t done = app.done, total = app.total;
        Text(g, app.undoMode ? L"Restoring files\x2026" : L"Organizing files\x2026", RectF(x, y, iw, 30), 19, t.text, true);
        AcquireSRWLockShared(&app.lock);
        wstring name = app.currentName;
        ReleaseSRWLockShared(&app.lock);
        Text(g, name, RectF(x, y + 44, iw, 20), 13, t.muted, false, Left, StringTrimmingEllipsisCharacter);
        Fill(g, RectF(x, y + 76, iw, 8), 4, t.track);
        if (app.shownProgress > 0.005f) Fill(g, RectF(x, y + 76, std::max(8.0f, iw * app.shownProgress), 8), 4, t.accent);
        Text(g, Num(done) + L" of " + Num(total), RectF(x, y + 92, iw, 20), 13, t.text);
        Button(g, BtnStop, RectF(r.X + mw - 148, by, 120, 36), app.cancel ? L"Stopping\x2026" : L"Stop", false, !app.cancel);
    } else {   // Summary
        const fo::Result& res = app.result;
        wstring title = res.cancelled ? L"Stopped" : res.failed ? L"Finished with some problems" : app.undoMode ? L"Files restored" : L"Folder organized";
        Text(g, title, RectF(x, y, iw, 30), 19, t.text, true);
        const wchar_t* lab[] = { L"Moved", L"Skipped", L"Failed" };
        int val[] = { res.moved, res.skipped, res.failed };
        Color col[] = { t.ok, t.warn, t.bad };
        float tw = (iw - 20) / 3;
        for (int i = 0; i < 3; ++i) {
            RectF b(x + i * (tw + 10), y + 42, tw, 66);
            app.tabs[i] = b;
            Fill(g, b, 8, app.sumFilter == i ? t.hotFill : t.bg);
            Stroke(g, b, 8, app.sumFilter == i ? col[i] : t.border, app.sumFilter == i ? 2.0f : 1.0f);
            Text(g, Num(val[i]), RectF(b.X, b.Y + 6, b.Width, 32), 22, col[i], true, Center);
            Text(g, lab[i], RectF(b.X, b.Y + 40, b.Width, 18), 12, t.muted, false, Center);
        }
        wstring note = res.journalOk ? (res.renamed ? Num(res.renamed) + L" renamed to avoid overwriting." : L"Click a box above to see its files.")
                                     : L"The undo record could not be saved. Check free space on C:.";
        Text(g, note, RectF(x, y + 114, iw, 20), 12.5f, res.journalOk ? t.muted : t.warn);
        RectF list(x, y + 140, iw, by - y - 154);
        gList[2] = list;
        Stroke(g, list, 6, t.border);
        std::vector<const fo::Entry*> rows;
        for (const auto& e : res.entries) if ((int)e.status == app.sumFilter) rows.push_back(&e);
        const float rh = 40;
        app.scrollMax[2] = std::max(0, (int)(rows.size() * rh - list.Height + 8));
        app.scroll[2] = std::min(std::max(app.scroll[2], 0), app.scrollMax[2]);
        GraphicsState state = g.Save();
        ClipTo(g, RectF(list.X + 1, list.Y + 1, list.Width - 2, list.Height - 2));
        if (rows.empty()) Text(g, L"No files here.", list, 13, t.muted, false, Center);
        for (size_t i = (size_t)(app.scroll[2] / rh); i < rows.size(); ++i) {
            float ry = list.Y + 4 + i * rh - app.scroll[2];
            if (ry > list.Y + list.Height) break;
            Text(g, rows[i]->name, RectF(list.X + 10, ry, list.Width - 28, 19), 13, t.text);
            Text(g, rows[i]->detail, RectF(list.X + 10, ry + 18, list.Width - 28, 17), 12, t.muted);
        }
        g.Restore(state);
        Scrollbar(g, list, app.scroll[2], app.scrollMax[2], rows.size() * rh + 8);
        if (res.failed) Button(g, BtnReport, RectF(x, by, 150, 36), L"Report a problem", false);
        Button(g, BtnOpen, RectF(r.X + mw - 292, by, 120, 36), L"Open folder", false, !app.undoMode);
        Button(g, BtnDone, RectF(r.X + mw - 160, by, 132, 36), L"Done", true);
    }
}

// ------------------------------------------------------------------ native edit controls
static LRESULT CALLBACK EditProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    bool ctrl = GetKeyState(VK_CONTROL) < 0;
    switch (msg) {
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE) { PostMessageW(app.hwnd, WM_KEYDOWN, VK_ESCAPE, 0); return 0; }
        if (h == gEdit && wp == VK_TAB) { SetFocus(app.hwnd); PostMessageW(app.hwnd, WM_KEYDOWN, VK_TAB, 0); return 0; }
        if (wp == 'A' && ctrl) { SendMessageW(h, EM_SETSEL, 0, -1); return 0; }
        if (h == gEdit && wp == VK_RETURN && ctrl) { PostMessageW(app.hwnd, WM_SENDKEY, 0, 0); return 0; }
        break;
    case WM_CHAR:
        if (wp == 27 || (h == gEdit && (wp == L'\t' || (wp == L'\n' && ctrl)))) return 0;   // no beeps for keys handled above
        break;
    }
    return CallWindowProcW(gEditOrig, h, msg, wp, lp);
}
static HFONT MakeFont(int px, const wchar_t* face) {
    return CreateFontW(-(int)(px * app.scale + 0.5f), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, face);
}
static void UpdateEditFont() {
    HFONT f = MakeFont(14, L"Segoe UI");
    SendMessageW(gEdit, WM_SETFONT, (WPARAM)f, TRUE);
    if (gEditFont) DeleteObject(gEditFont);
    gEditFont = f;
    HFONT r = MakeFont(14, L"Consolas");
    SendMessageW(gRules, WM_SETFONT, (WPARAM)r, TRUE);
    if (gRulesFont) DeleteObject(gRulesFont);
    gRulesFont = r;
}
// The text boxes are real Windows edit controls placed over the drawn UI, shown only when their page is visible and settled.
static void PlaceEdit(HWND e, bool show, RectF r, bool takeFocus) {
    if (show) {
        int x = (int)(r.X * app.scale), y = (int)(r.Y * app.scale), w = (int)(r.Width * app.scale), h = (int)(r.Height * app.scale);
        bool first = !IsWindowVisible(e);
        SetWindowPos(e, nullptr, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        if (first && takeFocus) SetFocus(e);
    } else if (IsWindowVisible(e)) {
        bool had = GetFocus() == e;
        ShowWindow(e, SW_HIDE);
        if (had) SetFocus(app.hwnd);
    }
}
static void SyncEdit() {
    if (!gEdit || !gRules) return;
    RECT rc;
    GetClientRect(app.hwnd, &rc);
    float W = rc.right / app.scale, H = rc.bottom / app.scale;
    PlaceEdit(gEdit, app.view == View::Feedback && app.modal >= 1.0f, FbGeom(W, H, 1.0f).edit, true);
    PlaceEdit(gRules, app.view == View::Main && app.page == Page::Rules, RulesGeom(W, H).edit, false);
}

static void Paint(HDC dc, int pw, int ph) {
    Bitmap back(pw, ph, PixelFormat32bppPARGB);
    {
        Graphics g(&back);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
        g.Clear(T().bg);
        g.ScaleTransform(app.scale, app.scale);
        float W = pw / app.scale, H = ph / app.scale;
        app.hits.clear();
        DrawMain(g, W, H);
        if (IsModal(app.view)) DrawModal(g, W, H);
    }
    Graphics screen(dc);
    screen.DrawImage(&back, 0, 0, pw, ph);
}

// ------------------------------------------------------------------ window
static void ApplyTitleBar() {
    HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
    if (!dwm) return;
    using Fn = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
    auto set = (Fn)(void*)GetProcAddress(dwm, "DwmSetWindowAttribute");
    BOOL dark = app.dark;
    if (set && FAILED(set(app.hwnd, 20, &dark, sizeof dark))) set(app.hwnd, 19, &dark, sizeof dark);
    FreeLibrary(dwm);
}
static const Hit* HitAt(LPARAM lp) {
    float x = GET_X_LPARAM(lp) / app.scale, y = GET_Y_LPARAM(lp) / app.scale;
    for (const auto& h : app.hits) if (h.enabled && h.r.Contains(x, y)) return &h;
    return nullptr;
}
static void MoveFocus(int step) {
    std::vector<const Hit*> hs;
    for (const auto& h : app.hits) if (h.enabled) hs.push_back(&h);
    if (hs.empty()) return;
    int n = (int)hs.size(), i = -1;
    for (int k = 0; k < n; ++k) if (hs[k]->id == app.focus && hs[k]->arg == app.focusArg) i = k;
    if (i < 0) i = step > 0 ? -1 : 0;
    const Hit* h = hs[(i + step + n) % n];
    app.focus = h->id;
    app.focusArg = h->arg;
    Redraw();
}
static bool FocusEnabled() {
    for (const auto& h : app.hits) if (h.id == app.focus && h.arg == app.focusArg) return h.enabled;
    return false;
}
static int* ScrollFor(int& maxOut) {
    int k = IsModal(app.view) ? (app.view == View::Summary ? 2 : -1) : app.view == View::Review ? 0 : (app.view == View::Main && app.page == Page::History) ? 1 : -1;
    if (k < 0) return nullptr;
    maxOut = app.scrollMax[k];
    return &app.scroll[k];
}

static LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        RECT rc;
        GetClientRect(hwnd, &rc);
        if (rc.right > 0 && rc.bottom > 0) Paint(dc, rc.right, rc.bottom);
        EndPaint(hwnd, &ps);
        SyncEdit();
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_SIZE: Redraw(); return 0;
    case WM_GETMINMAXINFO: {
        auto* mm = (MINMAXINFO*)lp;
        RECT work{};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        mm->ptMinTrackSize.x = std::min((LONG)(900 * app.scale), work.right - work.left);
        mm->ptMinTrackSize.y = std::min((LONG)(660 * app.scale), work.bottom - work.top);
        return 0;
    }
    case 0x02E0: { // WM_DPICHANGED
        app.scale = HIWORD(wp) / 96.0f;
        if (gEdit) UpdateEditFont();
        RECT* r = (RECT*)lp;
        SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        Redraw();
        return 0;
    }
    case WM_TITLEBAR: ApplyTitleBar(); return 0;
    case WM_SETTINGCHANGE:   // Windows switched between light and dark
        if (app.themeMode == 0 && lp && wcscmp((const wchar_t*)lp, L"ImmersiveColorSet") == 0) { EvalTheme(); ApplyTitleBar(); Redraw(); }
        return 0;
    case WM_TIMER: {
        if (wp == 2) { KillTimer(hwnd, 2); SaveDraft(); return 0; }   // typed text is kept if the app is closed
        if (wp == 3) { KillTimer(hwnd, 3); SaveRulesAndRescan(); return 0; }
        bool busy = false;
        for (int i = 0; i < IdCount; ++i) {
            float target = (app.hot == i && i && !app.hotArg) ? 1.0f : 0.0f;
            float d = target - app.hover[i];
            if (std::fabs(d) > 0.02f && app.anim) { app.hover[i] += d * 0.3f; busy = true; } else app.hover[i] = target;
        }
        if (IsModal(app.view) && app.modal < 1) { app.modal = std::min(1.0f, app.modal + 0.12f); busy = true; }
        if (app.view == View::Working) {
            float target = app.total ? (float)app.done / app.total : 0;
            app.shownProgress = app.anim ? app.shownProgress + (target - app.shownProgress) * 0.25f : target;
            if (std::fabs(target - app.shownProgress) > 0.003f) busy = true;
        }
        if (app.view == View::Feedback && GetTickCount64() < app.copiedUntil + 50) busy = true;   // "Copied!" label
        if (!busy) { KillTimer(hwnd, 1); app.animating = false; }
        Redraw();
        return 0;
    }
    case WM_MOUSEMOVE: {
        const Hit* h = HitAt(lp);
        Id id = h ? h->id : None;
        int arg = h ? h->arg : 0;
        if (id != app.hot || arg != app.hotArg) { app.hot = id; app.hotArg = arg; Animate(); }
        TRACKMOUSEEVENT tm{ sizeof tm, TME_LEAVE, hwnd, 0 };
        TrackMouseEvent(&tm);
        return 0;
    }
    case WM_MOUSELEAVE: app.hot = None; app.hotArg = 0; Animate(); return 0;
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT && app.hot != None) { SetCursor(LoadCursor(nullptr, IDC_HAND)); return TRUE; }
        break;
    case WM_LBUTTONDOWN: {
        const Hit* h = HitAt(lp);
        app.pressed = h ? h->id : None;
        app.pressedArg = h ? h->arg : 0;
        app.focus = None;
        SetCapture(hwnd);
        if (gRules && GetFocus() == gRules) SetFocus(hwnd);
        Redraw();
        return 0;
    }
    case WM_LBUTTONUP: {
        ReleaseCapture();
        const Hit* h = HitAt(lp);
        Id id = h ? h->id : None;
        int arg = h ? h->arg : 0;
        Id was = app.pressed;
        int wasArg = app.pressedArg;
        app.pressed = None;
        app.pressedArg = 0;
        if (app.view == View::Summary) {
            float x = GET_X_LPARAM(lp) / app.scale, y = GET_Y_LPARAM(lp) / app.scale;
            for (int i = 0; i < 3; ++i) if (app.tabs[i].Contains(x, y)) { app.sumFilter = i; app.scroll[2] = 0; }
        }
        if (id != None && id == was && arg == wasArg) Act(id, arg);
        Redraw();
        return 0;
    }
    case WM_MOUSEWHEEL: {
        int mx = 0;
        if (int* s = ScrollFor(mx)) { *s -= GET_WHEEL_DELTA_WPARAM(wp) / 2; Redraw(); }
        return 0;
    }
    case WM_KEYDOWN: {
        bool ctrl = GetKeyState(VK_CONTROL) < 0;
        if (wp == VK_TAB) MoveFocus(GetKeyState(VK_SHIFT) < 0 ? -1 : 1);
        else if ((wp == VK_RETURN || wp == VK_SPACE) && app.focus != None && FocusEnabled() && !(lp & (1 << 30))) Act(app.focus, app.focusArg);
        else if (wp == VK_ESCAPE) {
            if (app.view == View::Confirm || app.view == View::Message || app.view == View::Feedback || app.view == View::Sent) Act(BtnCancel);
            else if (app.view == View::Working) Act(BtnStop);
            else if (app.view == View::Summary) Act(BtnDone);
            else if (app.view == View::Review) Act(BtnBack);
        }
        else if (app.view == View::Main || app.view == View::Review) {
            if (ctrl && wp == 'O') Act(BtnSelect);
            else if (wp == VK_F5) Act(BtnRefresh);
            else if (wp == VK_F1) Act(BtnFeedback);
            else if (ctrl && wp >= '1' && wp <= '4') GoPage((Page)(wp - '1'));
        }
        if (app.view == View::Summary && (wp == VK_LEFT || wp == VK_RIGHT)) { app.sumFilter = (app.sumFilter + (wp == VK_LEFT ? 2 : 1)) % 3; app.scroll[2] = 0; Redraw(); }
        else if (wp == VK_UP || wp == VK_DOWN || wp == VK_PRIOR || wp == VK_NEXT) {
            int mx = 0;
            if (int* s = ScrollFor(mx)) { *s += (wp == VK_UP ? -40 : wp == VK_DOWN ? 40 : wp == VK_PRIOR ? -300 : 300); Redraw(); }
        }
        return 0;
    }
    case WM_DROPFILES: {
        HDROP drop = (HDROP)wp;
        UINT len = DragQueryFileW(drop, 0, nullptr, 0);
        wstring path(len + 1, 0);
        DragQueryFileW(drop, 0, &path[0], len + 1);
        path.resize(len);
        DragFinish(drop);
        DWORD attr = GetFileAttributesW(path.c_str());
        if ((app.view == View::Main || app.view == View::Review) && attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) {
            if (app.page != Page::Organize) app.page = Page::Organize;
            SetFolder(path);
        }
        return 0;
    }
    case WM_SCANNED: {
        std::unique_ptr<ScanMsg> m((ScanMsg*)lp);
        if (m->id == app.scanId) {
            app.scan = std::move(m->scan);
            app.excl.assign(app.scan.items.size(), 0);
            app.scanning = false;
            Redraw();
        }
        return 0;
    }
    case WM_PROGRESS: Animate(); return 0;
    case WM_SENDKEY: if (app.view == View::Feedback && CanSend()) Act(BtnSend); return 0;
    case WM_COMMAND:
        if (LOWORD(wp) == 100 && HIWORD(wp) == EN_CHANGE) { SetTimer(hwnd, 2, 800, nullptr); Redraw(); }
        if (LOWORD(wp) == 101 && HIWORD(wp) == EN_CHANGE) { ParseRulesNow(); SetTimer(hwnd, 3, 900, nullptr); Redraw(); }
        return 0;
    case WM_CTLCOLOREDIT:
        if ((HWND)lp == gEdit || (HWND)lp == gRules) {
            Theme t = T();
            Color bg = (HWND)lp == gRules ? t.bg : t.bg;
            HDC edc = (HDC)wp;
            SetTextColor(edc, RGB(t.text.GetR(), t.text.GetG(), t.text.GetB()));
            SetBkColor(edc, RGB(bg.GetR(), bg.GetG(), bg.GetB()));
            if (!gEditBrush || gEditBrushDark != app.dark) {
                if (gEditBrush) DeleteObject(gEditBrush);
                gEditBrush = CreateSolidBrush(RGB(bg.GetR(), bg.GetG(), bg.GetB()));
                gEditBrushDark = app.dark;
            }
            return (LRESULT)gEditBrush;
        }
        break;
    case WM_UPDATE: {
        std::unique_ptr<UpdMsg> m((UpdMsg*)lp);
        bool idle = !IsModal(app.view);   // never replace a dialog the user is busy with
        if (m->kind == 2) { app.upd = App::Upd::Downloading; app.updVersion = m->text; }
        else if (m->kind == 3) {
            app.upd = App::Upd::Ready; app.updVersion = m->text; app.updPath = m->path;
            if (m->manual && idle) Message(L"Update ready", L"Version " + m->text + L" is downloaded. It installs automatically when you close File Organizer, or click \"Install update\" to do it now.");
        } else {
            app.upd = App::Upd::Idle;
            if (m->manual && idle) {
                if (m->kind == 0) Message(L"You're up to date", L"File Organizer " + m->text + L" is the latest version.");
                else Message(L"Couldn't check for updates", m->text + L". Check your internet connection and try again.");
            }
        }
        Redraw();
        return 0;
    }
    case WM_FINISHED: {
        std::unique_ptr<fo::Result> r((fo::Result*)lp);
        if (app.worker.joinable()) app.worker.join();
        app.result = std::move(*r);
        app.hasRun = true;
        if (app.closeAfter) { DestroyWindow(hwnd); return 0; }
        app.sumFilter = app.result.failed ? 2 : 0;
        RefreshRuns();
        Open(View::Summary);
        return 0;
    }
    case WM_CLOSE:
        // never kill a move half way: finish the current file, then close
        if (app.view == View::Working) { app.cancel = true; app.closeAfter = true; Redraw(); return 0; }
        SaveDraft();
        RegSetStr(L"Rules", EditText(gRules));
        DestroyWindow(hwnd);
        return 0;
    case WM_QUERYENDSESSION: app.cancel = true; return TRUE;
    case WM_ENDSESSION:   // Windows is shutting down: let the current move and its record finish
        if (wp) app.ending = true;
        if (wp && app.worker.joinable()) { app.cancel = true; app.worker.join(); }
        return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int show) {
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    GdiplusStartupInput in;
    ULONG_PTR token;
    GdiplusStartup(&token, &in, nullptr);

    // theme: v1.x stored a plain Dark flag; keep honouring it until the user picks something in Settings
    DWORD oldDark = RegGet(kRegKey, L"Dark", 2);
    app.themeMode = (int)RegGet(kRegKey, L"ThemeMode", oldDark == 2 ? 0 : (oldDark ? 2 : 1));
    if (app.themeMode < 0 || app.themeMode > 2) app.themeMode = 0;
    app.accent = (int)RegGet(kRegKey, L"Accent", 0);
    if (app.accent < 0 || app.accent > 5) app.accent = 0;
    EvalTheme();
    BOOL anim = TRUE;
    SystemParametersInfoW(0x1042 /*SPI_GETCLIENTAREAANIMATION*/, 0, &anim, 0);
    app.anim = anim != FALSE;
    HDC screen = GetDC(nullptr);
    app.scale = GetDeviceCaps(screen, LOGPIXELSX) / 96.0f;
    ReleaseDC(nullptr, screen);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = Proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.hIconSm = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, 16, 16, 0);
    wc.lpszClassName = kClass;
    RegisterClassExW(&wc);

    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int w = std::min((int)(1000 * app.scale), (int)(work.right - work.left));
    int h = std::min((int)(720 * app.scale), (int)(work.bottom - work.top));
    app.hwnd = CreateWindowExW(0, kClass, L"File Organizer", WS_OVERLAPPEDWINDOW,
                               work.left + (work.right - work.left - w) / 2, work.top + (work.bottom - work.top - h) / 2, w, h,
                               nullptr, nullptr, inst, nullptr);
    if (!app.hwnd) return 1;
    ApplyTitleBar();
    gEdit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN, 0, 0, 10, 10, app.hwnd, (HMENU)100, inst, nullptr);
    SendMessageW(gEdit, EM_LIMITTEXT, 4000, 0);
    gEditOrig = (WNDPROC)SetWindowLongPtrW(gEdit, GWLP_WNDPROC, (LONG_PTR)EditProc);
    gRules = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN, 0, 0, 10, 10, app.hwnd, (HMENU)101, inst, nullptr);
    SendMessageW(gRules, EM_LIMITTEXT, 3900, 0);
    SetWindowLongPtrW(gRules, GWLP_WNDPROC, (LONG_PTR)EditProc);
    UpdateEditFont();
    SetWindowTextW(gEdit, RegGetStr(L"FeedbackDraft").c_str());   // an unsent draft from last time
    SetWindowTextW(gRules, RegGetStr(L"Rules").c_str());
    app.fbDiag = RegGet(kRegKey, L"FeedbackDiag", 1) != 0;
    DragAcceptFiles(app.hwnd, TRUE);
    LoadQuick();
    RefreshRuns();

    // a folder passed on the command line wins over the remembered one
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    app.opt.includeShortcuts = RegGet(kRegKey, L"Shortcuts", 0) != 0;
    app.opt.byMonth = RegGet(kRegKey, L"ByMonth", 0) != 0;
    ParseRulesNow();
    wstring start = (argv && argc > 1) ? argv[1] : RegGetStr(L"LastFolder");
    while (!start.empty() && start.back() == L'"') start.pop_back();   // "D:\" passed from Explorer arrives as D:"
    if (argv && argc > 1) {
        wchar_t full[32768];
        DWORD n = GetFullPathNameW(start.c_str(), 32768, full, nullptr);
        if (n && n < 32768) start.assign(full, n);
    }
    if (argv) LocalFree(argv);
    if (!start.empty() && GetFileAttributesW(start.c_str()) != INVALID_FILE_ATTRIBUTES) { app.folder = start; StartScan(); }

    // clean up installers left behind by earlier updates
    {
        wstring dir = UpdateDir();
        WIN32_FIND_DATAW fd;
        HANDLE hf = dir.empty() ? INVALID_HANDLE_VALUE : FindFirstFileW((dir + L"\\*.exe").c_str(), &fd);
        if (hf != INVALID_HANDLE_VALUE) {
            FILETIME now; GetSystemTimeAsFileTime(&now);
            do {
                ULONGLONG a = ((ULONGLONG)now.dwHighDateTime << 32) | now.dwLowDateTime, b = ((ULONGLONG)fd.ftLastWriteTime.dwHighDateTime << 32) | fd.ftLastWriteTime.dwLowDateTime;
                if (a > b && a - b > 24ULL * 3600 * 10000000) DeleteFileW((dir + L"\\" + fd.cFileName).c_str());
            } while (FindNextFileW(hf, &fd));
            FindClose(hf);
        }
    }
    ShowWindow(app.hwnd, show);
    UpdateWindow(app.hwnd);
    if (RegGet(kRegKey, L"AutoUpdate", 1) != 0) StartUpdateCheck(false);
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (app.worker.joinable()) app.worker.join();
    LaunchInstaller();   // a downloaded update installs as soon as the app is closed
    GdiplusShutdown(token);
    CoUninitialize();
    return 0;
}
