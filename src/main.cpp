// File Organizer - Win32 + GDI+ user interface. Custom drawn, no runtime dependencies.
#include "engine.h"
#include "updater.h"
#include "feedback.h"
#include "version.h"
#include <windowsx.h>
#include <objidl.h>
#include <shlobj.h>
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
static const wchar_t* kClass = L"FileOrganizerMainWindow";
static const wchar_t* kRegKey = L"Software\\FileOrganizer";

// ------------------------------------------------------------------ state
enum class View { Main, Confirm, Working, Summary, Message, Feedback, Sent };
enum Id { None, BtnTheme, BtnSelect, ChkShortcuts, ChkMonth, BtnRefresh, BtnOpen, BtnUndo, BtnOrganize, BtnCancel, BtnConfirm, BtnStop, BtnDone, BtnUpdate,
           BtnFeedback, BtnType0, BtnType1, BtnType2, BtnType3, ChkDiag, BtnSend, BtnCopy, BtnIssues, BtnEmail, BtnReport, BtnReopen };

struct Hit { Id id; RectF r; bool enabled; };

static struct App {
    HWND hwnd = nullptr;
    float scale = 1.0f;
    bool dark = false, anim = true;
    View view = View::Main;
    fo::Options opt;
    wstring folder;
    fo::Scan scan;
    bool scanning = false;
    int scanId = 0;
    // confirm / working / summary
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
    // ui
    std::vector<Hit> hits;
    Id hot = None, pressed = None, focus = None;
    float hover[32] = {};
    float modal = 0, shownProgress = 0;
    ULONGLONG openedAt = 0;
    int scroll = 0, scrollMax = 0, filter = 0;
    RectF listRect, tabs[3];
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
static HWND gEdit = nullptr;
static WNDPROC gEditOrig = nullptr;
static HFONT gEditFont = nullptr;
static HBRUSH gEditBrush = nullptr;
static bool gEditBrushDark = false;
#define WM_SENDKEY (WM_APP + 6)

struct UpdMsg { int kind; bool manual; wstring text; wstring path; };   // kind: 0 up to date, 1 error, 2 downloading, 3 ready

struct Theme { Color bg, card, border, text, muted, accent, accentHot, onAccent, hotFill, track, warn, warnBg, ok, bad; };
static Color Rgb(unsigned v, BYTE a = 255) { return Color(a, (v >> 16) & 255, (v >> 8) & 255, v & 255); }
static Theme T() {
    if (app.dark) return { Rgb(0x1b1b1d), Rgb(0x272729), Rgb(0x39393d), Rgb(0xf3f3f4), Rgb(0xa2a2aa), Rgb(0x4cb0f9), Rgb(0x6cbefb),
                           Rgb(0x06121c), Rgb(0x333337), Rgb(0x3b3b40), Rgb(0xf5c451), Rgb(0x3a3120), Rgb(0x5fd08a), Rgb(0xff7b72) };
    return { Rgb(0xf3f3f5), Rgb(0xffffff), Rgb(0xe2e2e6), Rgb(0x1a1a1c), Rgb(0x62626b), Rgb(0x0067c0), Rgb(0x1975c5),
             Rgb(0xffffff), Rgb(0xeeeef1), Rgb(0xe4e4e8), Rgb(0x8a5a00), Rgb(0xfff4d6), Rgb(0x107c41), Rgb(0xc42b1c) };
}
static const unsigned kCatColor[fo::CategoryCount] = { 0x2f9e6e, 0xd6455d, 0xb35bc9, 0x2b7cd3, 0x5865d8, 0xc98a1b, 0x0e93a8, 0x5c8a2e, 0x8a6d5a, 0xe0662b, 0x7a7f8c };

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
static void FindLastJournal() {
    app.undoJournal.clear();
    app.undoCount = 0;
    wstring dir = HistoryDir();
    std::vector<wstring> names;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(fo::Join(dir, L"*.journal").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do { names.push_back(fd.cFileName); } while (FindNextFileW(h, &fd));
    FindClose(h);
    // newest record that actually contains moves (a run where everything failed leaves an empty one)
    std::sort(names.rbegin(), names.rend());
    for (const auto& name : names) {
        std::vector<fo::Move> moves;
        wstring folder;
        if (fo::ReadJournal(fo::Join(dir, name), folder, moves) && !moves.empty()) {
            app.undoJournal = fo::Join(dir, name);
            app.undoFolder = folder;
            app.undoCount = moves.size();
            return;
        }
    }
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
struct Totals { size_t files = 0, move = 0, skip = 0; unsigned long long bytes = 0; size_t count[fo::CategoryCount] = {}; unsigned long long size[fo::CategoryCount] = {}; };
static Totals Sum() {
    Totals t;
    for (const auto& i : app.scan.items) {
        ++t.files;
        t.bytes += i.size;
        if (!i.skipReason.empty()) { ++t.skip; continue; }
        ++t.move;
        ++t.count[i.category];
        t.size[i.category] += i.size;
    }
    return t;
}

static void Redraw() { InvalidateRect(app.hwnd, nullptr, FALSE); }
static void Animate() {
    if (!app.animating) { app.animating = true; SetTimer(app.hwnd, 1, 16, nullptr); }
    Redraw();
}
static void Open(View v) {
    if (app.view == View::Main || v == View::Main) app.modal = app.anim ? 0.0f : 1.0f;
    app.view = v;
    app.openedAt = GetTickCount64();
    app.hits.clear();   // buttons of the previous screen must not receive queued clicks
    app.focus = None;
    app.pressed = None;
    app.hot = None;
    app.scroll = 0;
    Animate();
}
static void Message(const wstring& title, const wstring& text) {
    app.messageTitle = title;
    app.messageText = text;
    Open(View::Message);
}

// ------------------------------------------------------------------ actions
struct ScanMsg { int id; fo::Scan scan; };

static void StartScan() {
    if (app.folder.empty()) return;
    app.scanning = true;
    int id = ++app.scanId;
    app.scan = fo::Scan();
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
    Open(View::Working);
    HWND hwnd = app.hwnd;
    bool undo = app.undoMode;
    fo::Scan scan = app.scan;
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
static wstring EditText() {
    if (!gEdit) return L"";
    int n = GetWindowTextLengthW(gEdit);
    wstring s(n + 1, L'\0');
    GetWindowTextW(gEdit, &s[0], n + 1);
    s.resize(n);
    return s;
}
static void SaveDraft() { if (gEdit) RegSetStr(L"FeedbackDraft", EditText()); }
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
static bool CanSend() { return fb::Clean(EditText()).size() >= 5; }
static void OpenFeedback(int type) {
    if (type >= 0) app.fbType = type;
    Open(View::Feedback);
}
// The report is always copied first, so it survives a closed browser, a long text or a lost connection.
static void SendReport(bool email) {
    wstring msg = fb::Clean(EditText());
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

static void Act(Id id) {
    switch (id) {
    case BtnTheme: app.dark = !app.dark; RegSet(L"Dark", app.dark); SendMessageW(app.hwnd, WM_APP + 9, 0, 0); break;
    case BtnSelect: PickFolder(); break;
    case ChkShortcuts: app.opt.includeShortcuts = !app.opt.includeShortcuts; RegSet(L"Shortcuts", app.opt.includeShortcuts); StartScan(); break;
    case ChkMonth: app.opt.byMonth = !app.opt.byMonth; RegSet(L"ByMonth", app.opt.byMonth); StartScan(); break;
    case BtnRefresh: StartScan(); break;
    case BtnOpen: ShellExecuteW(app.hwnd, L"explore", app.folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL); break;
    case BtnOrganize: app.undoMode = false; Open(View::Confirm); break;
    case BtnUndo: FindLastJournal(); if (!app.undoJournal.empty()) { app.undoMode = true; Open(View::Confirm); } break;
    case BtnCancel: SaveDraft(); Open(View::Main); break;
    case BtnFeedback: OpenFeedback(-1); break;
    case BtnReport: OpenFeedback(fb::Bug); break;
    case BtnType0: case BtnType1: case BtnType2: case BtnType3: app.fbType = id - BtnType0; break;
    case ChkDiag: app.fbDiag = !app.fbDiag; RegSet(L"FeedbackDiag", app.fbDiag); break;
    case BtnSend: SendReport(false); break;
    case BtnEmail: SendReport(true); break;
    case BtnCopy:
        if (CanSend()) {
            CopyToClipboard(fb::FullReport(app.fbType, EditText(), app.fbDiag ? fb::Diagnostics(BuildEnv()) : L""));
            app.copiedUntil = GetTickCount64() + 2000;
            Animate();
        }
        break;
    case BtnIssues: if (wstring(UPDATE_REPO).size()) OpenUrl(fb::IssuesListUrl(UPDATE_REPO)); break;
    case BtnReopen: if (!app.sentUrl.empty()) OpenUrl(app.sentUrl); break;
    case BtnConfirm:
        // a double-click on "Organize Now" must not also confirm the dialog
        if (GetTickCount64() - app.openedAt > GetDoubleClickTime()) StartWork();
        break;
    case BtnStop: app.cancel = true; break;
    case BtnDone: Open(View::Main); FindLastJournal(); StartScan(); break;
    case BtnUpdate:
        if (app.upd == App::Upd::Ready) { app.relaunch = true; PostMessageW(app.hwnd, WM_CLOSE, 0, 0); }   // installs after the window closes
        else StartUpdateCheck(true);
        break;
    default: break;
    }
    Redraw();
}

// ------------------------------------------------------------------ drawing
static void RoundPath(GraphicsPath& p, RectF r, float rad) {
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
static void Card(Graphics& g, RectF r) { Fill(g, r, 8, T().card); Stroke(g, r, 8, T().border); }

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

static Color Mix(Color a, Color b, float t) {
    auto m = [t](int x, int y) { return (BYTE)(x + (y - x) * t); };
    return Color(m(a.GetA(), b.GetA()), m(a.GetR(), b.GetR()), m(a.GetG(), b.GetG()), m(a.GetB(), b.GetB()));
}
static void Button(Graphics& g, Id id, RectF r, const wstring& label, bool primary, bool enabled = true) {
    Theme t = T();
    float h = enabled ? app.hover[id] : 0;
    Color fill = primary ? Mix(t.accent, t.accentHot, h) : Mix(t.card, t.hotFill, h);
    Color fg = primary ? t.onAccent : t.text;
    if (!enabled) { fill = t.track; fg = t.muted; }
    if (enabled && app.pressed == id && app.hot == id) fill = Mix(fill, t.bg, 0.2f);
    Fill(g, r, 6, fill);
    if (!primary && enabled) Stroke(g, r, 6, t.border);
    if (app.focus == id) Stroke(g, RectF(r.X - 3, r.Y - 3, r.Width + 6, r.Height + 6), 8, t.text, 1.5f);
    Text(g, label, r, 14, fg, primary, Center);
    app.hits.push_back({ id, r, enabled });
}

// small vector icons, drawn in a 24x24 box
static void Icon(Graphics& g, int cat, float x, float y, Color c) {
    Pen p(c, 1.7f);
    p.SetLineCap(LineCapRound, LineCapRound, DashCapRound);
    p.SetLineJoin(LineJoinRound);
    SolidBrush b(c);
    auto L = [&](float x1, float y1, float x2, float y2) { g.DrawLine(&p, x + x1, y + y1, x + x2, y + y2); };
    auto Box = [&](float l, float t, float w, float h, float rad) { GraphicsPath path; RoundPath(path, RectF(x + l, y + t, w, h), rad); g.DrawPath(&p, &path); };
    auto Page = [&] { L(6, 3, 14, 3); L(14, 3, 19, 8); L(19, 8, 19, 21); L(19, 21, 6, 21); L(6, 21, 6, 3); };
    switch (cat) {
    case fo::Images: Box(3, 4, 18, 16, 3); g.FillEllipse(&b, x + 7, y + 8, 3.5f, 3.5f); L(5, 18, 11, 13); L(11, 13, 14, 16); L(14, 16, 17, 12); L(17, 12, 21, 16); break;
    case fo::Videos: { Box(3, 5, 18, 14, 3); PointF tri[] = { {x + 10, y + 9}, {x + 15.5f, y + 12}, {x + 10, y + 15} }; g.FillPolygon(&b, tri, 3); break; }
    case fo::Music: L(9, 17, 9, 5); L(9, 5, 19, 3); L(19, 3, 19, 15); g.FillEllipse(&b, x + 4, y + 15, 5.5f, 4.5f); g.FillEllipse(&b, x + 14, y + 13, 5.5f, 4.5f); break;
    case fo::Documents: Page(); L(9, 12, 16, 12); L(9, 16, 16, 16); break;
    case fo::Software: Box(3, 3, 7.5f, 7.5f, 1.5f); Box(13.5f, 3, 7.5f, 7.5f, 1.5f); Box(3, 13.5f, 7.5f, 7.5f, 1.5f); Box(13.5f, 13.5f, 7.5f, 7.5f, 1.5f); break;
    case fo::Archives: Box(3, 4, 18, 5, 1.5f); L(5, 9, 5, 20); L(5, 20, 19, 20); L(19, 20, 19, 9); L(10, 13, 14, 13); break;
    case fo::WebFiles: g.DrawEllipse(&p, x + 3, y + 3, 18.f, 18.f); g.DrawEllipse(&p, x + 8, y + 3, 8.f, 18.f); L(3, 12, 21, 12); break;
    case fo::Code: L(8, 7, 3, 12); L(3, 12, 8, 17); L(16, 7, 21, 12); L(21, 12, 16, 17); L(14, 5, 10, 19); break;
    case fo::Fonts: L(4, 20, 11, 4); L(11, 4, 13, 4); L(13, 4, 20, 20); L(7, 14, 17, 14); break;
    case fo::Design: L(4, 20, 6, 14); L(6, 14, 16, 4); L(16, 4, 20, 8); L(20, 8, 10, 18); L(10, 18, 4, 20); L(13, 7, 17, 11); break;
    default: Page(); g.FillEllipse(&b, x + 8.5f, y + 13, 2.2f, 2.2f); g.FillEllipse(&b, x + 11.5f, y + 13, 2.2f, 2.2f); g.FillEllipse(&b, x + 14.5f, y + 13, 2.2f, 2.2f); break;
    }
}
static void FolderIcon(Graphics& g, float x, float y, float s, Color c) {
    Fill(g, RectF(x, y + 2 * s, 11 * s, 8 * s), 2 * s, c);
    Fill(g, RectF(x, y + 5 * s, 24 * s, 16 * s), 2.5f * s, c);
}

static void DrawMain(Graphics& g, float W, float H) {
    Theme t = T();
    Totals sum = Sum();
    float m = 28, w = W - 2 * m;
    bool has = !app.folder.empty();
    bool ready = has && !app.scanning && app.scan.error.empty();

    // header
    Fill(g, RectF(m, 20, 40, 40), 10, t.accent);
    FolderIcon(g, m + 9, 29, 0.92f, t.onAccent);
    Text(g, L"File Organizer", RectF(m + 52, 17, 400, 28), 20, t.text, true);
    Text(g, L"Sort a folder into categories. Nothing is deleted.", RectF(m + 52, 44, W - m - 112 - 10 - 156 - 10 - 92 - 12 - (m + 52), 20), 13, t.muted);
    Text(g, L"v" APP_VERSION, RectF(m + 52 + 150, 22, 80, 24), 12, t.muted);
    {
        bool ready = app.upd == App::Upd::Ready;
        wstring label = app.upd == App::Upd::Checking ? L"Checking\x2026" : app.upd == App::Upd::Downloading ? L"Downloading " + app.updVersion + L"\x2026" :
                        ready ? L"Install update " + app.updVersion : L"Check for updates";
        Button(g, BtnUpdate, RectF(W - m - 112 - 10 - 156, 24, 156, 32), label, ready, app.upd == App::Upd::Idle || ready);
        Button(g, BtnFeedback, RectF(W - m - 112 - 10 - 156 - 10 - 92, 24, 92, 32), L"Feedback", false);
    }
    Button(g, BtnTheme, RectF(W - m - 112, 24, 112, 32), app.dark ? L"Light mode" : L"Dark mode", false);

    // folder card
    RectF fc(m, 78, w, 112);
    Card(g, fc);
    FolderIcon(g, m + 20, 97, 1.5f, Rgb(0xe8b339));
    Text(g, L"SELECTED FOLDER", RectF(m + 72, 93, 300, 18), 11, t.muted, true);
    Text(g, has ? app.folder : L"No folder selected. Choose one, or drag a folder here.", RectF(m + 72, 112, w - 72 - 190, 24), 15,
         has ? t.text : t.muted, false, Left, StringTrimmingEllipsisPath);
    Button(g, BtnSelect, RectF(W - m - 164, 98, 144, 36), L"Select Folder", !has);
    // checkboxes
    auto check = [&](Id id, float cx, bool on, const wchar_t* label, float labelW) {
        RectF box(cx, 158, 18, 18);
        if (on) {
            Fill(g, box, 4, t.accent);
            Pen tick(t.onAccent, 2);
            PointF pts[] = { {box.X + 4, box.Y + 9}, {box.X + 7.5f, box.Y + 12.5f}, {box.X + 14, box.Y + 5.5f} };
            g.DrawLines(&tick, pts, 3);
        } else Stroke(g, box, 4, Mix(t.muted, t.card, 0.3f), 1.5f);
        if (app.focus == id) Stroke(g, RectF(box.X - 3, box.Y - 3, 24, 24), 6, t.text, 1.5f);
        Text(g, label, RectF(cx + 26, 156, labelW, 22), 13, t.text);
        app.hits.push_back({ id, RectF(box.X, 154, 26 + labelW, 26), true });
    };
    check(ChkShortcuts, m + 20, app.opt.includeShortcuts, L"Also move shortcuts", 140);
    check(ChkMonth, m + 210, app.opt.byMonth, L"Sort into month folders (Images\\2026-12)", 290);
    Button(g, BtnRefresh, RectF(W - m - 164, 148, 68, 30), L"Rescan", false, has && !app.scanning);
    Button(g, BtnOpen, RectF(W - m - 88, 148, 68, 30), L"Open", false, has);

    // statistics
    float gap = 12, sw = (w - 3 * gap) / 4, sy = 202;
    const wchar_t* labels[] = { L"Files in folder", L"Total size", L"Ready to organize", L"Will stay put" };
    wstring values[] = { Num(sum.files), HumanSize(sum.bytes), Num(sum.move), Num(sum.skip) };
    for (int i = 0; i < 4; ++i) {
        RectF r(m + i * (sw + gap), sy, sw, 70);
        Card(g, r);
        Text(g, labels[i], RectF(r.X + 14, r.Y + 9, r.Width - 20, 18), 12, t.muted);
        Text(g, ready ? values[i] : L"\x2013", RectF(r.X + 12, r.Y + 30, r.Width - 20, 32), 22, i == 2 && ready && sum.move ? t.accent : t.text, true);
    }

    // category tiles
    float footer = 76;
    float top = sy + 70 + 14;
    wstring note = app.scanning ? L"Scanning folder\x2026" : !app.scan.error.empty() ? app.scan.error : app.scan.warning;
    if (!note.empty()) {
        RectF r(m, top, w, 34);
        Fill(g, r, 6, app.scanning ? t.hotFill : t.warnBg);
        Text(g, note, RectF(r.X + 12, r.Y, r.Width - 20, r.Height), 13, app.scanning ? t.text : t.warn);
        top += 44;
    }
    float cw = (w - 3 * gap) / 4;
    float ch = std::min(84.0f, (H - footer - top - 2 * gap - 10) / 3);
    for (int c = 0; c < fo::CategoryCount; ++c) {
        RectF r(m + (c % 4) * (cw + gap), top + (c / 4) * (ch + gap), cw, ch);
        Card(g, r);
        bool on = ready && sum.count[c];
        Color col = Rgb(kCatColor[c]);
        float cy = r.Y + (r.Height - 38) / 2;
        Fill(g, RectF(r.X + 12, cy, 38, 38), 9, Rgb(kCatColor[c], app.dark ? 60 : 30));
        Icon(g, c, r.X + 19, cy + 7, col);
        Text(g, fo::CategoryName(c), RectF(r.X + 60, cy, r.Width - 66, 20), 13, t.text, true);
        Text(g, on ? Files(sum.count[c]) + L" \x00b7 " + HumanSize(sum.size[c]) : L"No files", RectF(r.X + 60, cy + 20, r.Width - 66, 18), 12, on ? t.text : t.muted);
        if (on && r.Height >= 66) {   // share of the files to be moved
            float full = r.Width - 74, by = cy + 43;
            Fill(g, RectF(r.X + 60, by, full, 4), 2, t.track);
            Fill(g, RectF(r.X + 60, by, std::max(4.0f, full * sum.count[c] / sum.move), 4), 2, col);
        }
    }

    // footer
    SolidBrush line(t.border);
    g.FillRectangle(&line, 0.0f, H - footer, W, 1.0f);
    wstring status = !has ? L"Select a folder to begin. Tip: right-click any folder in Explorer." : !ready ? L"" :
        sum.move ? L"Only files directly in this folder are moved. Subfolders are left alone." : L"Nothing to organize here.";
    Text(g, status, RectF(m, H - footer + 18, w - 350, 40), 13, t.muted);
    Button(g, BtnUndo, RectF(W - m - 330, H - footer + 18, 134, 40), L"Undo last run", false, !app.undoJournal.empty());
    Button(g, BtnOrganize, RectF(W - m - 184, H - footer + 18, 184, 40), L"Organize Now", true, ready && sum.move > 0);
}

struct FbGeometry { RectF dlg, box, edit; };
static FbGeometry FbGeom(float W, float H, float ease) {
    float mw = 560, mh = std::min(540.0f, H - 40);
    FbGeometry f;
    f.dlg = RectF((W - mw) / 2, (H - mh) / 2 + (1 - ease) * 18, mw, mh);
    f.box = RectF(f.dlg.X + 28, f.dlg.Y + 22 + 150, mw - 56, 150);
    f.edit = RectF(f.box.X + 8, f.box.Y + 8, f.box.Width - 16, f.box.Height - 16);
    return f;
}

static void DrawModal(Graphics& g, float W, float H) {
    Theme t = T();
    float ease = 1 - (1 - app.modal) * (1 - app.modal);
    SolidBrush shade(Color((BYTE)(130 * ease), 0, 0, 0));
    g.FillRectangle(&shade, 0.0f, 0.0f, W, H);
    app.hits.clear();

    float mw = 560, mh = app.view == View::Summary ? std::min(540.0f, H - 40) : app.view == View::Working ? 230 : app.view == View::Message ? 220 : app.view == View::Feedback ? std::min(540.0f, H - 40) : app.view == View::Sent ? 340 : app.undoMode ? 270 : 500;
    RectF r((W - mw) / 2, (H - mh) / 2 + (1 - ease) * 18, mw, mh);
    Fill(g, r, 12, t.card);
    Stroke(g, r, 12, t.border);
    float x = r.X + 28, iw = mw - 56, y = r.Y + 22, by = r.Y + r.Height - 58;

    if (app.view == View::Message) {
        Text(g, app.messageTitle, RectF(x, y, iw, 30), 19, t.text, true);
        Text(g, app.messageText, RectF(x, y + 44, iw, 90), 14, t.muted, false, Left, StringTrimmingEllipsisWord, true);
        Button(g, BtnCancel, RectF(r.X + mw - 148, by, 120, 36), L"OK", true);
    } else if (app.view == View::Confirm && app.undoMode) {
        Text(g, L"Undo the last run?", RectF(x, y, iw, 30), 19, t.text, true);
        Text(g, Files(app.undoCount) + L" will be moved back to:", RectF(x, y + 44, iw, 22), 14, t.text);
        Text(g, app.undoFolder, RectF(x, y + 68, iw, 22), 14, t.text, true, Left, StringTrimmingEllipsisPath);
        Text(g, L"Nothing is overwritten: if a name is taken, the file gets a number. The category folders stay where they are.",
             RectF(x, y + 106, iw, 60), 13, t.muted, false, Left, StringTrimmingEllipsisWord, true);
        Button(g, BtnCancel, RectF(r.X + mw - 292, by, 120, 36), L"Cancel", false);
        Button(g, BtnConfirm, RectF(r.X + mw - 160, by, 132, 36), L"Undo", true);
    } else if (app.view == View::Confirm) {
        Totals s = Sum();
        Text(g, L"Move " + Files(s.move) + L"?", RectF(x, y, iw, 30), 19, t.text, true);
        Text(g, app.folder, RectF(x, y + 32, iw, 20), 13, t.muted, false, Left, StringTrimmingEllipsisPath);
        float ly = y + 66;
        for (int c = 0; c < fo::CategoryCount; ++c) {
            if (!s.count[c]) continue;
            Icon(g, c, x, ly, Rgb(kCatColor[c]));
            Text(g, fo::CategoryName(c), RectF(x + 34, ly, 220, 24), 13, t.text);
            Text(g, Files(s.count[c]), RectF(x + iw - 200, ly, 200, 24), 13, t.muted, false, Right);
            ly += 24;
        }
        float ny = r.Y + mh - 132;
        if (!app.scan.warning.empty()) {
            Fill(g, RectF(x, ny - 12, iw, 48), 6, t.warnBg);
            Text(g, app.scan.warning, RectF(x + 10, ny - 7, iw - 20, 40), 12.5f, t.warn, true, Left, StringTrimmingEllipsisWord, true);
        }
        Text(g, Num(s.skip) + L" will stay put. Nothing is deleted or overwritten.", RectF(x, ny + 42, iw, 20), 12.5f, t.muted);
        Button(g, BtnCancel, RectF(r.X + mw - 292, by, 120, 36), L"Cancel", false);
        Button(g, BtnConfirm, RectF(r.X + mw - 160, by, 132, 36), L"Move files", true);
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
            Fill(g, c, 6, sel ? t.accent : Mix(t.card, t.hotFill, app.hover[id]));
            if (!sel) Stroke(g, c, 6, t.border);
            if (app.focus == id) Stroke(g, RectF(c.X - 3, c.Y - 3, c.Width + 6, c.Height + 6), 8, t.text, 1.5f);
            Text(g, names[i], c, 14, sel ? t.onAccent : t.text, sel, Center);
            app.hits.push_back({ id, c, true });
        }
        Text(g, L"Your message", RectF(x, y + 126, 200, 20), 12, t.muted, true);
        Text(g, Num(GetWindowTextLengthW(gEdit)) + L" / 4,000", RectF(x + iw - 150, y + 126, 150, 20), 12, t.muted, false, Right);
        Fill(g, G.box, 8, t.bg);
        Stroke(g, G.box, 8, t.border);
        RectF cb(x, y + 318, 18, 18);
        if (app.fbDiag) {
            Fill(g, cb, 4, t.accent);
            Pen tick(t.onAccent, 2);
            PointF pts[] = { {cb.X + 4, cb.Y + 9}, {cb.X + 7.5f, cb.Y + 12.5f}, {cb.X + 14, cb.Y + 5.5f} };
            g.DrawLines(&tick, pts, 3);
        } else Stroke(g, cb, 4, Mix(t.muted, t.card, 0.3f), 1.5f);
        if (app.focus == ChkDiag) Stroke(g, RectF(cb.X - 3, cb.Y - 3, 24, 24), 6, t.text, 1.5f);
        Text(g, L"Include technical details (app and Windows version, settings, counts from the last run). Never file names or folders.",
             RectF(x + 28, y + 314, iw - 28, 40), 12.5f, t.text, false, Left, StringTrimmingEllipsisWord, true);
        app.hits.push_back({ ChkDiag, RectF(x, y + 312, iw, 44), true });
        Text(g, L"You review the report on GitHub before anything is posted.", RectF(x, y + 362, iw, 20), 12.5f, t.muted);
        bool ok = CanSend();
        auto link = [&](Id id, RectF rc, const wchar_t* s, bool en) {
            Text(g, s, rc, 13, en ? Mix(t.accent, t.accentHot, app.hover[id]) : t.muted, false, Left);
            app.hits.push_back({ id, rc, en });
        };
        link(BtnIssues, RectF(x, y + 386, 170, 20), L"Browse existing issues", wstring(UPDATE_REPO).size() > 0);
        if (wstring(FEEDBACK_EMAIL).size()) link(BtnEmail, RectF(x + 190, y + 386, 200, 20), L"Send by email instead", ok);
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
            Fill(g, RectF(x, sy + 2, 24, 24), 12, Rgb(0x0067c0, app.dark ? 70 : 30));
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
    } else {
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
            Fill(g, b, 8, app.filter == i ? t.hotFill : t.bg);
            Stroke(g, b, 8, app.filter == i ? col[i] : t.border, app.filter == i ? 2.0f : 1.0f);
            Text(g, Num(val[i]), RectF(b.X, b.Y + 6, b.Width, 32), 22, col[i], true, Center);
            Text(g, lab[i], RectF(b.X, b.Y + 40, b.Width, 18), 12, t.muted, false, Center);
        }
        wstring note = res.journalOk ? (res.renamed ? Num(res.renamed) + L" renamed to avoid overwriting." : L"Click a box above to see its files.")
                                     : L"The undo record could not be saved. Check free space on C:.";
        Text(g, note, RectF(x, y + 114, iw, 20), 12.5f, res.journalOk ? t.muted : t.warn);
        RectF list(x, y + 140, iw, by - y - 154);
        app.listRect = list;
        Stroke(g, list, 6, t.border);
        std::vector<const fo::Entry*> rows;
        for (const auto& e : res.entries) if ((int)e.status == app.filter) rows.push_back(&e);
        const float rh = 40;
        app.scrollMax = std::max(0, (int)(rows.size() * rh - list.Height + 8));
        app.scroll = std::min(std::max(app.scroll, 0), app.scrollMax);
        GraphicsState state = g.Save();
        g.SetClip(RectF(list.X + 1, list.Y + 1, list.Width - 2, list.Height - 2));
        if (rows.empty()) Text(g, L"No files here.", list, 13, t.muted, false, Center);
        for (size_t i = (size_t)(app.scroll / rh); i < rows.size(); ++i) {
            float ry = list.Y + 4 + i * rh - app.scroll;
            if (ry > list.Y + list.Height) break;
            Text(g, rows[i]->name, RectF(list.X + 10, ry, list.Width - 28, 19), 13, t.text);
            Text(g, rows[i]->detail, RectF(list.X + 10, ry + 18, list.Width - 28, 17), 12, t.muted);
        }
        g.Restore(state);
        if (app.scrollMax) {
            float th = std::max(24.0f, list.Height * list.Height / (rows.size() * rh));
            Fill(g, RectF(list.X + list.Width - 8, list.Y + 3 + (list.Height - 6 - th) * app.scroll / app.scrollMax, 4, th), 2, t.muted);
        }
        if (res.failed) Button(g, BtnReport, RectF(x, by, 150, 36), L"Report a problem", false);
        Button(g, BtnOpen, RectF(r.X + mw - 292, by, 120, 36), L"Open folder", false, !app.undoMode);
        Button(g, BtnDone, RectF(r.X + mw - 160, by, 132, 36), L"Done", true);
    }
}

static LRESULT CALLBACK EditProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    bool ctrl = GetKeyState(VK_CONTROL) < 0;
    switch (msg) {
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE) { PostMessageW(app.hwnd, WM_KEYDOWN, VK_ESCAPE, 0); return 0; }
        if (wp == VK_TAB) { SetFocus(app.hwnd); PostMessageW(app.hwnd, WM_KEYDOWN, VK_TAB, 0); return 0; }
        if (wp == 'A' && ctrl) { SendMessageW(h, EM_SETSEL, 0, -1); return 0; }
        if (wp == VK_RETURN && ctrl) { PostMessageW(app.hwnd, WM_SENDKEY, 0, 0); return 0; }
        break;
    case WM_CHAR:
        if (wp == L'\t' || wp == 27 || (wp == L'\n' && ctrl)) return 0;   // no beeps for keys handled above
        break;
    }
    return CallWindowProcW(gEditOrig, h, msg, wp, lp);
}
static void UpdateEditFont() {
    HFONT f = CreateFontW(-(int)(14 * app.scale + 0.5f), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    SendMessageW(gEdit, WM_SETFONT, (WPARAM)f, TRUE);
    if (gEditFont) DeleteObject(gEditFont);
    gEditFont = f;
}
// The text box is a real Windows edit control placed over the drawn dialog, shown only once the dialog has finished opening.
static void SyncEdit() {
    if (!gEdit) return;
    if (app.view == View::Feedback && app.modal >= 1.0f) {
        RECT rc;
        GetClientRect(app.hwnd, &rc);
        RectF e = FbGeom(rc.right / app.scale, rc.bottom / app.scale, 1.0f).edit;
        int x = (int)(e.X * app.scale), y = (int)(e.Y * app.scale), w = (int)(e.Width * app.scale), h = (int)(e.Height * app.scale);
        bool first = !IsWindowVisible(gEdit);
        SetWindowPos(gEdit, nullptr, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        if (first) SetFocus(gEdit);
    } else if (IsWindowVisible(gEdit)) {
        bool had = GetFocus() == gEdit;
        ShowWindow(gEdit, SW_HIDE);
        if (had) SetFocus(app.hwnd);
    }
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
        if (app.view != View::Main) DrawModal(g, W, H);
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
static Id HitTest(LPARAM lp) {
    float x = GET_X_LPARAM(lp) / app.scale, y = GET_Y_LPARAM(lp) / app.scale;
    for (const auto& h : app.hits) if (h.enabled && h.r.Contains(x, y)) return h.id;
    return None;
}
static void MoveFocus(int step) {
    std::vector<Id> ids;
    for (const auto& h : app.hits) if (h.enabled) ids.push_back(h.id);
    if (ids.empty()) return;
    auto it = std::find(ids.begin(), ids.end(), app.focus);
    int n = (int)ids.size(), i = it == ids.end() ? (step > 0 ? -1 : 0) : (int)(it - ids.begin());
    app.focus = ids[(i + step + n) % n];
    Redraw();
}
static bool Enabled(Id id) {
    for (const auto& h : app.hits) if (h.id == id) return h.enabled;
    return false;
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
        mm->ptMinTrackSize.x = std::min((LONG)(800 * app.scale), work.right - work.left);
        mm->ptMinTrackSize.y = std::min((LONG)(640 * app.scale), work.bottom - work.top);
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
    case WM_APP + 9: ApplyTitleBar(); return 0;
    case WM_TIMER: {
        if (wp == 2) { KillTimer(hwnd, 2); SaveDraft(); return 0; }   // typed text is kept if the app is closed
        bool busy = false;
        for (int i = 0; i < 32; ++i) {
            float target = (app.hot == i && i) ? 1.0f : 0.0f;
            float d = target - app.hover[i];
            if (std::fabs(d) > 0.02f && app.anim) { app.hover[i] += d * 0.3f; busy = true; } else app.hover[i] = target;
        }
        if (app.view != View::Main && app.modal < 1) { app.modal = std::min(1.0f, app.modal + 0.12f); busy = true; }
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
        Id h = HitTest(lp);
        if (h != app.hot) { app.hot = h; Animate(); }
        TRACKMOUSEEVENT tm{ sizeof tm, TME_LEAVE, hwnd, 0 };
        TrackMouseEvent(&tm);
        return 0;
    }
    case WM_MOUSELEAVE: app.hot = None; Animate(); return 0;
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT && app.hot != None) { SetCursor(LoadCursor(nullptr, IDC_HAND)); return TRUE; }
        break;
    case WM_LBUTTONDOWN:
        app.pressed = HitTest(lp);
        app.focus = None;
        SetCapture(hwnd);
        Redraw();
        return 0;
    case WM_LBUTTONUP: {
        ReleaseCapture();
        Id h = HitTest(lp), was = app.pressed;
        app.pressed = None;
        if (app.view == View::Summary) {
            float x = GET_X_LPARAM(lp) / app.scale, y = GET_Y_LPARAM(lp) / app.scale;
            for (int i = 0; i < 3; ++i) if (app.tabs[i].Contains(x, y)) { app.filter = i; app.scroll = 0; }
        }
        if (h != None && h == was) Act(h);
        Redraw();
        return 0;
    }
    case WM_MOUSEWHEEL:
        if (app.view == View::Summary) { app.scroll -= GET_WHEEL_DELTA_WPARAM(wp) / 2; Redraw(); }
        return 0;
    case WM_KEYDOWN:
        if (wp == VK_TAB) MoveFocus(GetKeyState(VK_SHIFT) < 0 ? -1 : 1);
        else if ((wp == VK_RETURN || wp == VK_SPACE) && app.focus != None && Enabled(app.focus) && !(lp & (1 << 30))) Act(app.focus);
        else if (wp == VK_ESCAPE) {
            if (app.view == View::Confirm || app.view == View::Message || app.view == View::Feedback || app.view == View::Sent) Act(BtnCancel);
            else if (app.view == View::Working) Act(BtnStop);
            else if (app.view == View::Summary) Act(BtnDone);
        }
        else if (wp == 'O' && GetKeyState(VK_CONTROL) < 0 && app.view == View::Main) Act(BtnSelect);
        else if (wp == VK_F5 && app.view == View::Main) Act(BtnRefresh);
        else if (wp == VK_F1 && app.view == View::Main) Act(BtnFeedback);
        else if (app.view == View::Summary && (wp == VK_LEFT || wp == VK_RIGHT)) { app.filter = (app.filter + (wp == VK_LEFT ? 2 : 1)) % 3; app.scroll = 0; Redraw(); }
        else if (app.view == View::Summary && (wp == VK_UP || wp == VK_DOWN)) { app.scroll += wp == VK_UP ? -40 : 40; Redraw(); }
        return 0;
    case WM_DROPFILES: {
        HDROP drop = (HDROP)wp;
        UINT len = DragQueryFileW(drop, 0, nullptr, 0);
        wstring path(len + 1, 0);
        DragQueryFileW(drop, 0, &path[0], len + 1);
        path.resize(len);
        DragFinish(drop);
        DWORD attr = GetFileAttributesW(path.c_str());
        if (app.view == View::Main && attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) SetFolder(path);
        return 0;
    }
    case WM_SCANNED: {
        std::unique_ptr<ScanMsg> m((ScanMsg*)lp);
        if (m->id == app.scanId) { app.scan = std::move(m->scan); app.scanning = false; Redraw(); }
        return 0;
    }
    case WM_PROGRESS: Animate(); return 0;
    case WM_SENDKEY: if (app.view == View::Feedback && CanSend()) Act(BtnSend); return 0;
    case WM_COMMAND:
        if (LOWORD(wp) == 100 && HIWORD(wp) == EN_CHANGE) { SetTimer(hwnd, 2, 800, nullptr); Redraw(); }
        return 0;
    case WM_CTLCOLOREDIT:
        if ((HWND)lp == gEdit) {
            Theme t = T();
            HDC edc = (HDC)wp;
            SetTextColor(edc, RGB(t.text.GetR(), t.text.GetG(), t.text.GetB()));
            SetBkColor(edc, RGB(t.bg.GetR(), t.bg.GetG(), t.bg.GetB()));
            if (!gEditBrush || gEditBrushDark != app.dark) {
                if (gEditBrush) DeleteObject(gEditBrush);
                gEditBrush = CreateSolidBrush(RGB(t.bg.GetR(), t.bg.GetG(), t.bg.GetB()));
                gEditBrushDark = app.dark;
            }
            return (LRESULT)gEditBrush;
        }
        break;
    case WM_UPDATE: {
        std::unique_ptr<UpdMsg> m((UpdMsg*)lp);
        bool idle = app.view == View::Main;   // never replace a dialog the user is busy with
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
        app.filter = app.result.failed ? 2 : 0;
        FindLastJournal();
        Open(View::Summary);
        return 0;
    }
    case WM_CLOSE:
        // never kill a move half way: finish the current file, then close
        if (app.view == View::Working) { app.cancel = true; app.closeAfter = true; Redraw(); return 0; }
        SaveDraft();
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

    bool systemLight = RegGet(L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme", 1) != 0;
    app.dark = RegGet(kRegKey, L"Dark", systemLight ? 0 : 1) != 0;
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
    int w = std::min((int)(940 * app.scale), (int)(work.right - work.left));
    int h = std::min((int)(700 * app.scale), (int)(work.bottom - work.top));
    app.hwnd = CreateWindowExW(0, kClass, L"File Organizer", WS_OVERLAPPEDWINDOW,
                               work.left + (work.right - work.left - w) / 2, work.top + (work.bottom - work.top - h) / 2, w, h,
                               nullptr, nullptr, inst, nullptr);
    if (!app.hwnd) return 1;
    ApplyTitleBar();
    gEdit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN, 0, 0, 10, 10, app.hwnd, (HMENU)100, inst, nullptr);
    SendMessageW(gEdit, EM_LIMITTEXT, 4000, 0);
    gEditOrig = (WNDPROC)SetWindowLongPtrW(gEdit, GWLP_WNDPROC, (LONG_PTR)EditProc);
    UpdateEditFont();
    SetWindowTextW(gEdit, RegGetStr(L"FeedbackDraft").c_str());   // an unsent draft from last time
    app.fbDiag = RegGet(kRegKey, L"FeedbackDiag", 1) != 0;
    DragAcceptFiles(app.hwnd, TRUE);
    FindLastJournal();

    // a folder passed on the command line wins over the remembered one
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    app.opt.includeShortcuts = RegGet(kRegKey, L"Shortcuts", 0) != 0;
    app.opt.byMonth = RegGet(kRegKey, L"ByMonth", 0) != 0;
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
        HANDLE h = dir.empty() ? INVALID_HANDLE_VALUE : FindFirstFileW((dir + L"\\*.exe").c_str(), &fd);
        if (h != INVALID_HANDLE_VALUE) {
            FILETIME now; GetSystemTimeAsFileTime(&now);
            do {
                ULONGLONG a = ((ULONGLONG)now.dwHighDateTime << 32) | now.dwLowDateTime, b = ((ULONGLONG)fd.ftLastWriteTime.dwHighDateTime << 32) | fd.ftLastWriteTime.dwLowDateTime;
                if (a > b && a - b > 24ULL * 3600 * 10000000) DeleteFileW((dir + L"\\" + fd.cFileName).c_str());
            } while (FindNextFileW(h, &fd));
            FindClose(h);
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
