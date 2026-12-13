#include "engine.h"
#include <algorithm>
#include <cwchar>
#include <map>
#include <set>

namespace fo {

static const wchar_t* kNames[CategoryCount] = { L"Images", L"Videos", L"Music", L"Documents", L"Software",
    L"Archives", L"Web Files", L"Code", L"Fonts", L"Design Files", L"Others" };
const wchar_t* CategoryName(int c) { return kNames[(c >= 0 && c < CategoryCount) ? c : Others]; }

static const wchar_t* kExt[CategoryCount - 1] = {
 // Images
 L"jpg jpeg jpe jfif png gif bmp dib tif tiff webp heic heif avif ico cur svg svgz raw cr2 cr3 nef nrw arw srf sr2 dng orf rw2 raf pef srw x3f jp2 j2k jxl tga pcx ppm pgm pbm pnm hdr exr dds wmf emf apng",
 // Videos
 L"mp4 m4v mkv avi mov wmv flv f4v webm mpg mpeg mpe m2v 3gp 3g2 mts m2ts vob ogv rm rmvb asf divx xvid mxf swf srt vtt ass ssa sub",
 // Music
 L"mp3 wav flac aac m4a m4b m4r ogg oga opus wma aiff aif aifc alac ape wv mid midi amr au ra mka ac3 dts caf dsf m3u m3u8 pls cue",
 // Documents
 L"pdf doc docx docm dot dotx odt rtf txt text md markdown tex log wps wpd pages xls xlsx xlsm xlsb xlt xltx ods csv tsv numbers ppt pptx pptm pps ppsx pot potx odp key epub mobi azw azw3 fb2 djvu xps oxps odg odf one pub msg eml vcf ics vsd vsdx mpp accdb mdb",
 // Software
 L"exe msi msix msixbundle appx appxbundle msp msu apk apks apkm xapk aab obb ipa jar deb rpm appimage dmg pkg com scr dll sys drv ocx cab appinstaller vsix crx xpi",
 // Archives
 L"zip rar 7z tar gz tgz bz2 tbz tbz2 xz txz zst tzst lz lz4 lzma lzh lha z arj ace zipx war ear iso img vhd vhdx vmdk r00 r01 r02 z01 z02 001 002 003 part1",
 // Web Files
 L"html htm xhtml mhtml mht css scss sass less js mjs cjs jsx php phtml asp aspx jsp vue svelte astro webmanifest wasm rss atom htaccess",
 // Code
 L"c h cc cpp cxx hpp hh hxx cs java kt kts py pyw ipynb rb go rs swift m mm dart scala lua pl pm r jl f f90 f95 for pas asm s v sv vhd vhdl sql ts tsx sh bash zsh bat cmd ps1 psm1 vbs ahk json jsonc xml yaml yml toml ini cfg conf properties gradle cmake mk sln csproj vcxproj hs clj ex exs erl elm groovy proto smali dex class pyc o obj lib a lock env reg inf",
 // Fonts
 L"ttf otf woff woff2 eot fon fnt ttc pfb pfm bdf pcf dfont",
 // Design Files
 L"psd psb ai eps indd indt idml xd fig sketch afdesign afphoto afpub cdr xcf kra clip procreate aep aet prproj drp veg blend fbx stl 3ds max ma mb c4d dwg dxf skp step stp iges igs glb gltf 3mf cube lut abr ase aco",
};

static bool EndsWith(const std::wstring& s, const wchar_t* t) { size_t n = wcslen(t); return s.size() >= n && s.compare(s.size() - n, n, t) == 0; }
static std::wstring Lower(std::wstring s) { if (!s.empty()) CharLowerBuffW(&s[0], (DWORD)s.size()); return s; }

static const std::map<std::wstring, int>& ExtMap() {
    static const std::map<std::wstring, int> map = [] {
        std::map<std::wstring, int> m;
        for (int c = 0; c < CategoryCount - 1; ++c) {
            std::wstring list = kExt[c];
            size_t at = 0;
            while (at < list.size()) {
                size_t end = list.find(L' ', at);
                if (end == std::wstring::npos) end = list.size();
                m.emplace(list.substr(at, end - at), c);   // first category wins
                at = end + 1;
            }
        }
        return m;
    }();
    return map;
}

static std::wstring Extension(const std::wstring& name) {
    size_t dot = name.find_last_of(L'.');
    if (dot == std::wstring::npos || dot + 1 == name.size()) return L"";
    return Lower(name.substr(dot + 1));
}

int CategoryFor(const std::wstring& name) {
    auto it = ExtMap().find(Extension(name));
    return it == ExtMap().end() ? Others : it->second;
}

std::wstring NumberedName(const std::wstring& name, int n) {
    size_t dot = name.find_last_of(L'.');
    if (dot == std::wstring::npos || dot == 0) dot = name.size();
    // keep double extensions such as .tar.gz together
    if (dot >= 4 && Lower(name.substr(dot - 4, 4)) == L".tar" && dot > 4) dot -= 4;
    std::wstring suffix = L" (" + std::to_wstring(n) + L")";
    std::wstring stem = name.substr(0, dot), ext = name.substr(dot);
    // NTFS limits a single name to 255 characters
    if (stem.size() + suffix.size() + ext.size() > 255 && ext.size() + suffix.size() < 255) {
        stem.resize(255 - ext.size() - suffix.size());
        if (!stem.empty() && stem.back() >= 0xD800 && stem.back() <= 0xDBFF) stem.pop_back();
    }
    return stem + suffix + ext;
}

std::wstring Join(const std::wstring& dir, const std::wstring& name) {
    if (!dir.empty() && (dir.back() == L'\\' || dir.back() == L'/')) return dir + name;
    return dir + L"\\" + name;
}

std::wstring LongPath(const std::wstring& p) {
    if (p.compare(0, 4, L"\\\\?\\") == 0) return p;
    if (p.compare(0, 2, L"\\\\") == 0) return L"\\\\?\\UNC\\" + p.substr(2);
    if (p.size() >= 3 && p[1] == L':') return L"\\\\?\\" + p;
    return p;
}

std::wstring ErrorText(DWORD code) {
    switch (code) {
    case ERROR_SHARING_VIOLATION: case ERROR_LOCK_VIOLATION: return L"File is open in another program";
    case ERROR_ACCESS_DENIED: return L"Access denied (in use or no permission)";
    case ERROR_FILE_NOT_FOUND: case ERROR_PATH_NOT_FOUND: return L"File or folder no longer exists";
    case ERROR_DISK_FULL: return L"Disk is full";
    case ERROR_WRITE_PROTECT: return L"Drive is write-protected";
    case ERROR_FILENAME_EXCED_RANGE: return L"Path is too long";
    case ERROR_NOT_SAME_DEVICE: return L"Destination is on a different drive";
    }
    wchar_t* msg = nullptr;
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                   nullptr, code, 0, (wchar_t*)&msg, 0, nullptr);
    std::wstring out = msg ? msg : (L"Windows error " + std::to_wstring(code));
    if (msg) LocalFree(msg);
    while (!out.empty() && (out.back() == L'\n' || out.back() == L'\r' || out.back() == L' ')) out.pop_back();
    return out;
}

// ---------------------------------------------------------------- protected folders

static std::wstring FinalPath(const std::wstring& p) {
    std::wstring out = p;
    HANDLE h = CreateFileW(LongPath(p).c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        std::vector<wchar_t> buf(32768);
        DWORD n = GetFinalPathNameByHandleW(h, buf.data(), (DWORD)buf.size(), 0);
        if (n && n < buf.size()) out.assign(buf.data(), n);
        CloseHandle(h);
    }
    if (out.compare(0, 8, L"\\\\?\\UNC\\") == 0) out = L"\\\\" + out.substr(8);
    else if (out.compare(0, 4, L"\\\\?\\") == 0) out = out.substr(4);
    while (!out.empty() && out.back() == L'\\') out.pop_back();
    return Lower(out);
}

static std::wstring Env(const wchar_t* name) {
    wchar_t buf[MAX_PATH * 2];
    DWORD n = GetEnvironmentVariableW(name, buf, MAX_PATH * 2);
    return (n && n < MAX_PATH * 2) ? std::wstring(buf, n) : L"";
}

static bool Within(const std::wstring& path, const std::wstring& root) {
    return !root.empty() && (path == root || (path.size() > root.size() && path.compare(0, root.size(), root) == 0 && path[root.size()] == L'\\'));
}

std::wstring ProtectedReason(const std::wstring& folder) {
    std::wstring p = FinalPath(folder);
    wchar_t win[MAX_PATH] = L"";
    GetWindowsDirectoryW(win, MAX_PATH);
    std::wstring windows = FinalPath(win);
    if (windows.size() >= 2 && p == windows.substr(0, 2))
        return L"This is the root of your Windows drive. Choose a folder inside it instead.";
    const std::wstring roots[] = { windows, Env(L"ProgramFiles"), Env(L"ProgramFiles(x86)"), Env(L"ProgramW6432"), Env(L"ProgramData") };
    for (const auto& r : roots)
        if (!r.empty() && Within(p, FinalPath(r)))
            return L"This is a Windows or program folder. Moving files here could break your PC.";
    if (p.compare(0, 2, L"\\\\") == 0) {   // \\host\C$ would sidestep the checks above
        size_t share = p.find(L'\\', 2);
        if (share != std::wstring::npos) {
            size_t end = p.find(L'\\', share + 1);
            std::wstring name = p.substr(share + 1, end == std::wstring::npos ? end : end - share - 1);
            if (!name.empty() && name.back() == L'$') return L"Administrative network shares are protected.";
        }
    } else if (p.size() >= 2 && p[1] == L':') {   // a Windows installation on another drive
        std::wstring drive = p.substr(0, 2);
        if (GetFileAttributesW((drive + L"\\Windows\\System32\\ntoskrnl.exe").c_str()) != INVALID_FILE_ATTRIBUTES)
            for (const wchar_t* dir : { L"\\windows", L"\\program files", L"\\program files (x86)", L"\\programdata" })
                if (Within(p, drive + dir)) return L"This belongs to a Windows installation and is protected.";
    }
    std::wstring slashed = p + L"\\";
    for (const wchar_t* part : { L"\\appdata\\", L"\\$recycle.bin\\", L"\\system volume information\\" })
        if (slashed.find(part) != std::wstring::npos)
            return L"This folder holds system or application data and is protected.";
    return L"";
}

// ---------------------------------------------------------------- scanning

// .ts is both TypeScript and MPEG transport stream; the latter has a sync byte every 188 bytes.
static bool IsTransportStream(const std::wstring& path) {
    HANDLE h = CreateFileW(LongPath(path).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    unsigned char buf[377];
    DWORD got = 0;
    bool ok = ReadFile(h, buf, sizeof buf, &got, nullptr) && got == sizeof buf && buf[0] == 0x47 && buf[188] == 0x47 && buf[376] == 0x47;
    CloseHandle(h);
    return ok;
}

static std::wstring SkipReason(const WIN32_FIND_DATAW& fd, const std::wstring& full, const Options& opt, const std::wstring& self) {
    std::wstring name = fd.cFileName, ext = Extension(name);
    if (fd.dwFileAttributes & FILE_ATTRIBUTE_SYSTEM) return L"System file";
    if (fd.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN) return L"Hidden file";
    // symbolic links only; OneDrive and other cloud files are also reparse points and are fine
    if ((fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && (fd.dwReserved0 & 0x20000000)) return L"Symbolic link";
    if (!name.empty() && name[0] == L'.') return L"Configuration file (starts with a dot)";
    if (name.compare(0, 2, L"~$") == 0) return L"Temporary Office lock file";
    if (ext == L"crdownload" || ext == L"part" || ext == L"partial" || ext == L"download" || ext == L"opdownload" || ext == L"tmp" || ext == L"!ut")
        return L"Unfinished download or temporary file";
    if (!opt.includeShortcuts && (ext == L"lnk" || ext == L"url" || ext == L"appref-ms")) return L"Shortcut";
    if (!self.empty() && Lower(full) == self) return L"This application";
    return L"";
}

Scan ScanFolder(const std::wstring& folder, const Options& opt) {
    Scan s;
    s.folder = folder;
    DWORD attr = GetFileAttributesW(LongPath(folder).c_str());
    if (attr == INVALID_FILE_ATTRIBUTES) { s.error = ErrorText(GetLastError()); return s; }
    if (!(attr & FILE_ATTRIBUTE_DIRECTORY)) { s.error = L"That is not a folder."; return s; }
    s.error = ProtectedReason(folder);
    if (!s.error.empty()) return s;

    wchar_t exe[MAX_PATH * 4] = L"";
    GetModuleFileNameW(nullptr, exe, MAX_PATH * 4);
    std::wstring self = Lower(exe);

    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(LongPath(Join(folder, L"*")).c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) {
        DWORD e = GetLastError();
        if (e != ERROR_FILE_NOT_FOUND) s.error = ErrorText(e);
        return s;
    }
    bool program = false, project = false;
    do {
        std::wstring name = fd.cFileName, low = Lower(name);
        if (name == L"." || name == L"..") continue;
        if (low == L".git" || low == L"node_modules") project = true;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { ++s.folders; continue; }
        std::wstring ext = Extension(name);
        if (ext == L"dll") program = true;
        if (low == L"index.html" || low == L"package.json" || low == L"makefile" || low == L"cmakelists.txt" ||
            low == L"androidmanifest.xml" || low == L"requirements.txt" || ext == L"sln" || ext == L"csproj" || low == L"build.gradle")
            project = true;
        Item it;
        it.name = name;
        it.size = ((unsigned long long)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
        std::wstring full = Join(folder, name);
        it.skipReason = SkipReason(fd, full, opt, self);
        it.category = CategoryFor(name);
        for (const auto& rule : opt.rules)
            if (WildcardMatch(rule.pattern, name)) { it.folder = rule.folder; break; }
        if (opt.byMonth) {
            FILETIME local;
            SYSTEMTIME st;
            if (FileTimeToLocalFileTime(&fd.ftLastWriteTime, &local) && FileTimeToSystemTime(&local, &st) && st.wYear >= 1980) {
                wchar_t buf[16];
                swprintf(buf, 16, L"%04d-%02d", st.wYear, st.wMonth);
                it.month = buf;
            }
        }
        // do not open cloud-only files just to look at them (that would download them)
        if (ext == L"ts" && it.skipReason.empty() && !(fd.dwFileAttributes & (FILE_ATTRIBUTE_OFFLINE | 0x00400000)) && IsTransportStream(full))
            it.category = Videos;
        s.items.push_back(it);
    } while (FindNextFileW(h, &fd));
    DWORD e = GetLastError();
    FindClose(h);
    if (e != ERROR_NO_MORE_FILES) { s.error = ErrorText(e); s.items.clear(); return s; }

    std::sort(s.items.begin(), s.items.end(), [](const Item& a, const Item& b) {
        return CompareStringOrdinal(a.name.c_str(), -1, b.name.c_str(), -1, TRUE) == CSTR_LESS_THAN;
    });
    if (program) s.warning = L"This looks like a program folder (it contains .dll files). Moving them can stop the program from starting.";
    else if (project) s.warning = L"This looks like a code or website project. Moving files can break links and builds.";
    return s;
}

// ---------------------------------------------------------------- journal (UTF-16LE, tab separated)

static bool WriteLine(HANDLE h, const std::wstring& line) {
    std::wstring l = line + L"\n";
    DWORD bytes = (DWORD)(l.size() * sizeof(wchar_t)), done = 0;
    return WriteFile(h, l.data(), bytes, &done, nullptr) && done == bytes;
}

// size and last-write time: both survive a rename, so a mismatch means a different or edited file
static std::wstring Stamp(const std::wstring& path) {
    WIN32_FILE_ATTRIBUTE_DATA d;
    if (!GetFileAttributesExW(LongPath(path).c_str(), GetFileExInfoStandard, &d)) return L"";
    unsigned long long size = ((unsigned long long)d.nFileSizeHigh << 32) | d.nFileSizeLow;
    unsigned long long time = ((unsigned long long)d.ftLastWriteTime.dwHighDateTime << 32) | d.ftLastWriteTime.dwLowDateTime;
    return std::to_wstring(size) + L":" + std::to_wstring(time);
}

bool ReadJournal(const std::wstring& path, std::wstring& folder, std::vector<Move>& moves) {
    folder.clear();
    moves.clear();
    HANDLE h = CreateFileW(LongPath(path).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    GetFileSizeEx(h, &size);
    if (size.QuadPart <= 0 || size.QuadPart > (256 << 20)) { CloseHandle(h); return false; }
    std::wstring all((size_t)size.QuadPart / sizeof(wchar_t), L'\0');
    DWORD got = 0;
    BOOL ok = ReadFile(h, &all[0], (DWORD)(all.size() * sizeof(wchar_t)), &got, nullptr);
    CloseHandle(h);
    if (!ok) return false;
    all.resize(got / sizeof(wchar_t));
    size_t at = 0;
    bool first = true;
    // a line without its newline was cut off mid-write and is ignored
    for (size_t end; (end = all.find(L'\n', at)) != std::wstring::npos; at = end + 1) {
        std::wstring line = all.substr(at, end - at);
        if (first) { folder = line; first = false; continue; }
        if (line == L"!") { if (!moves.empty()) moves.pop_back(); continue; }
        size_t tab = line.find(L'\t');
        if (tab == std::wstring::npos) continue;
        size_t tab2 = line.find(L'\t', tab + 1);
        Move m;
        m.original = line.substr(0, tab);
        m.moved = line.substr(tab + 1, tab2 == std::wstring::npos ? tab2 : tab2 - tab - 1);
        if (tab2 != std::wstring::npos) m.stamp = line.substr(tab2 + 1);
        moves.push_back(m);
    }
    return !folder.empty();
}

// ---------------------------------------------------------------- moving

// Moves src into dir under `name`, or "name (n).ext" if taken. MoveFileExW is called without
// MOVEFILE_REPLACE_EXISTING, so Windows itself refuses to overwrite: there is no check-then-move gap.
// MOVEFILE_COPY_ALLOWED is also omitted, so a move is always a rename and never copy + delete.
// `before` records the intended name ahead of each attempt; `withdraw` retracts it if the move fails.
static DWORD MoveNoOverwrite(const std::wstring& src, const std::wstring& dir, const std::wstring& name, std::wstring& finalName,
                             const std::function<bool(const std::wstring&)>& before = nullptr,
                             const std::function<void()>& withdraw = nullptr) {
    for (int n = 0; n < 10000; ++n) {
        finalName = n ? NumberedName(name, n) : name;
        std::wstring dst = Join(dir, finalName);
        if (GetFileAttributesW(LongPath(dst).c_str()) != INVALID_FILE_ATTRIBUTES) continue;
        if (before && !before(finalName)) return ERROR_WRITE_FAULT;
        if (MoveFileExW(LongPath(src).c_str(), LongPath(dst).c_str(), 0)) return ERROR_SUCCESS;
        DWORD e = GetLastError();
        if (withdraw) withdraw();
        if (e != ERROR_ALREADY_EXISTS && e != ERROR_FILE_EXISTS) return e;
    }
    return ERROR_FILE_EXISTS;
}

// Returns the folder name to use for a category, creating it if needed. Existing folders are reused.
// A file or a junction/symlink occupying the name is left alone and a numbered folder is used.
static bool CategoryFolder(const std::wstring& root, const std::wstring& base, std::wstring& out, DWORD& error) {
    for (int n = 0; n < 100; ++n) {
        out = base;
        if (n) out += L" (" + std::to_wstring(n) + L")";
        std::wstring full = Join(root, out);
        if (CreateDirectoryW(LongPath(full).c_str(), nullptr)) return true;
        error = GetLastError();
        if (error != ERROR_ALREADY_EXISTS) return false;
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW(LongPath(full).c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE) { error = GetLastError(); return false; }
        FindClose(h);
        bool link = (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && (fd.dwReserved0 & 0x20000000);
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !link) { out = fd.cFileName; return true; }
    }
    return false;
}

static void Add(Result& r, const std::wstring& name, Status st, const std::wstring& detail) {
    r.entries.push_back({ name, st, detail });
    if (st == Status::Moved) ++r.moved; else if (st == Status::Skipped) ++r.skipped; else ++r.failed;
}

Result Organize(const Scan& scan, const std::wstring& journalPath, const Progress& progress, const std::atomic<bool>* cancel) {
    Result r;
    std::wstring blocked = scan.error.empty() ? ProtectedReason(scan.folder) : scan.error;
    HANDLE journal = INVALID_HANDLE_VALUE;
    std::map<std::wstring, std::wstring> folders;   // "category|month" -> relative folder
    size_t total = scan.items.size();

    for (size_t i = 0; i < total; ++i) {
        const Item& it = scan.items[i];
        if (progress) progress(i, total, it.name);
        if (cancel && cancel->load()) r.cancelled = true;
        if (r.cancelled) { Add(r, it.name, Status::Skipped, L"Cancelled"); continue; }
        if (!blocked.empty()) { Add(r, it.name, Status::Failed, blocked); continue; }
        if (!it.skipReason.empty()) { Add(r, it.name, Status::Skipped, it.skipReason); continue; }

        std::wstring src = Join(scan.folder, it.name);
        DWORD attr = GetFileAttributesW(LongPath(src).c_str());
        if (attr == INVALID_FILE_ATTRIBUTES) {
            DWORD e = GetLastError();
            bool gone = e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND;
            Add(r, it.name, gone ? Status::Skipped : Status::Failed, ErrorText(e));
            continue;
        }
        if (attr & FILE_ATTRIBUTE_DIRECTORY) { Add(r, it.name, Status::Skipped, L"Now a folder"); continue; }

        // the undo record must exist before anything moves
        if (journal == INVALID_HANDLE_VALUE && r.journalOk && !journalPath.empty()) {
            journal = CreateFileW(LongPath(journalPath).c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_NEW,
                                  FILE_ATTRIBUTE_NORMAL, nullptr);
            if (journal == INVALID_HANDLE_VALUE || !WriteLine(journal, scan.folder)) r.journalOk = false;
        }
        if (!r.journalOk) { Add(r, it.name, Status::Failed, L"Not moved: the undo record could not be saved"); continue; }

        DWORD error = 0;
        std::wstring base = it.folder.empty() ? std::wstring(CategoryName(it.category)) : it.folder;
        std::wstring& dirName = folders[Lower(base) + L"|" + it.month];
        if (dirName.empty()) {
            std::wstring made;
            if (!ValidFolderName(base) || !CategoryFolder(scan.folder, base, made, error)) {
                Add(r, it.name, Status::Failed, ValidFolderName(base) ? L"Could not create folder: " + ErrorText(error) : L"Invalid folder name in a custom rule");
                continue;
            }
            if (!it.month.empty()) {
                // month folder inside the category; a file or link with that name is never reused
                std::wstring monthPath = Join(Join(scan.folder, made), it.month);
                if (!CreateDirectoryW(LongPath(monthPath).c_str(), nullptr)) {
                    DWORD e = GetLastError();
                    WIN32_FIND_DATAW fd;
                    HANDLE h = e == ERROR_ALREADY_EXISTS ? FindFirstFileW(LongPath(monthPath).c_str(), &fd) : INVALID_HANDLE_VALUE;
                    bool ok = h != INVALID_HANDLE_VALUE && (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
                              !((fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && (fd.dwReserved0 & 0x20000000));
                    if (h != INVALID_HANDLE_VALUE) FindClose(h);
                    if (!ok) { Add(r, it.name, Status::Failed, L"Could not create folder: " + ErrorText(e == ERROR_ALREADY_EXISTS ? ERROR_FILE_EXISTS : e)); continue; }
                }
                made = Join(made, it.month);
            }
            dirName = made;
        }
        std::wstring finalName, stamp = Stamp(src);
        std::function<bool(const std::wstring&)> before;
        std::function<void()> withdraw;
        if (journal != INVALID_HANDLE_VALUE) {
            before = [&](const std::wstring& to) {
                if (WriteLine(journal, it.name + L"\t" + Join(dirName, to) + L"\t" + stamp)) return true;
                r.journalOk = false;
                return false;
            };
            withdraw = [&] { if (!WriteLine(journal, L"!")) r.journalOk = false; };
        }
        error = MoveNoOverwrite(src, Join(scan.folder, dirName), it.name, finalName, before, withdraw);
        if (error) { Add(r, it.name, Status::Failed, r.journalOk ? ErrorText(error) : L"Not moved: the undo record could not be saved"); continue; }

        if (finalName != it.name) {
            ++r.renamed;
            Add(r, it.name, Status::Moved, Join(dirName, finalName) + L"  (renamed, name was taken)");
        } else Add(r, it.name, Status::Moved, dirName);
    }
    if (journal != INVALID_HANDLE_VALUE) CloseHandle(journal);
    if (progress) progress(total, total, L"");
    return r;
}

// A journal entry must stay inside the folder it was recorded for.
static bool SafeRelative(const std::wstring& rel, int separators) {
    if (rel.empty() || rel.find(L':') != std::wstring::npos || rel.find(L'/') != std::wstring::npos) return false;
    int count = 0;
    size_t at = 0;
    for (;;) {
        size_t end = rel.find(L'\\', at);
        std::wstring part = rel.substr(at, end == std::wstring::npos ? end : end - at);
        if (part.empty() || part == L"." || part == L"..") return false;
        if (end == std::wstring::npos) break;
        ++count;
        at = end + 1;
    }
    return count == separators;
}

Result Undo(const std::wstring& journalPath, const Progress& progress, const std::atomic<bool>* cancel) {
    Result r;
    std::wstring folder;
    std::vector<Move> moves;
    if (!ReadJournal(journalPath, folder, moves)) { Add(r, L"Undo record", Status::Failed, L"Could not be read"); return r; }
    DWORD folderAttr = GetFileAttributesW(LongPath(folder).c_str());
    // e.g. an unplugged drive: report a failure so the undo record is kept for later
    if (folderAttr == INVALID_FILE_ATTRIBUTES || !(folderAttr & FILE_ATTRIBUTE_DIRECTORY)) {
        Add(r, folder, Status::Failed, L"Folder is not available. Reconnect the drive and try again.");
        return r;
    }
    std::wstring blocked = ProtectedReason(folder);
    size_t total = moves.size();
    for (size_t i = 0; i < total; ++i) {
        const std::wstring& original = moves[total - 1 - i].original;
        const std::wstring& moved = moves[total - 1 - i].moved;
        const std::wstring& stamp = moves[total - 1 - i].stamp;
        if (progress) progress(i, total, original);
        if (cancel && cancel->load()) r.cancelled = true;
        if (r.cancelled) { Add(r, original, Status::Skipped, L"Cancelled"); continue; }
        if (!blocked.empty() || !SafeRelative(original, 0) || !(SafeRelative(moved, 1) || SafeRelative(moved, 2))) { Add(r, original, Status::Failed, L"Invalid or protected path"); continue; }
        std::wstring src = Join(folder, moved);
        DWORD attr = GetFileAttributesW(LongPath(src).c_str());
        if (attr == INVALID_FILE_ATTRIBUTES) {
            DWORD e = GetLastError();
            // only a definite "not there" is a skip; anything else keeps the undo record alive
            bool gone = (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) &&
                        GetFileAttributesW(LongPath(folder).c_str()) != INVALID_FILE_ATTRIBUTES;
            Add(r, original, gone ? Status::Skipped : Status::Failed, gone ? L"No longer at " + moved : ErrorText(e));
            continue;
        }
        if (attr & FILE_ATTRIBUTE_DIRECTORY) { Add(r, original, Status::Skipped, L"Now a folder: " + moved); continue; }
        bool linked = false;
        for (size_t cut = moved.find(L'\\'); cut != std::wstring::npos; cut = moved.find(L'\\', cut + 1)) {
            WIN32_FIND_DATAW pd;
            HANDLE ph = FindFirstFileW(LongPath(Join(folder, moved.substr(0, cut))).c_str(), &pd);
            if (ph == INVALID_HANDLE_VALUE) continue;
            FindClose(ph);
            if ((pd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && (pd.dwReserved0 & 0x20000000)) linked = true;
        }
        if (linked) { Add(r, original, Status::Failed, L"The category folder is now a link"); continue; }
        if (!stamp.empty() && Stamp(src) != stamp) { Add(r, original, Status::Skipped, L"Changed since organizing, left at " + moved); continue; }
        std::wstring finalName;
        DWORD error = MoveNoOverwrite(src, folder, original, finalName);
        if (error) { Add(r, original, Status::Failed, ErrorText(error)); continue; }
        if (finalName != original) { ++r.renamed; Add(r, original, Status::Moved, L"Restored as " + finalName); }
        else Add(r, original, Status::Moved, L"Restored");
    }
    if (progress) progress(total, total, L"");
    return r;
}

// ---------------------------------------------------------------- custom rules

bool WildcardMatch(const std::wstring& patternIn, const std::wstring& nameIn) {
    std::wstring p = Lower(patternIn), n = Lower(nameIn);
    size_t pi = 0, ni = 0, star = std::wstring::npos, mark = 0;
    while (ni < n.size()) {
        if (pi < p.size() && (p[pi] == L'?' || p[pi] == n[ni])) { ++pi; ++ni; }
        else if (pi < p.size() && p[pi] == L'*') { star = pi++; mark = ni; }
        else if (star != std::wstring::npos) { pi = star + 1; ni = ++mark; }
        else return false;
    }
    while (pi < p.size() && p[pi] == L'*') ++pi;
    return pi == p.size();
}

bool ValidFolderName(const std::wstring& name) {
    if (name.empty() || name.size() > 60 || name == L"." || name == L"..") return false;
    if (name.back() == L'.' || name.back() == L' ' || name.front() == L' ') return false;
    for (wchar_t c : name) if (c < 32 || wcschr(L"<>:\"/\\|?*", c)) return false;
    static const wchar_t* reserved[] = { L"con", L"prn", L"aux", L"nul", L"com1", L"com2", L"com3", L"com4", L"com5", L"com6", L"com7", L"com8", L"com9",
                                         L"lpt1", L"lpt2", L"lpt3", L"lpt4", L"lpt5", L"lpt6", L"lpt7", L"lpt8", L"lpt9" };
    std::wstring stem = Lower(name.substr(0, name.find(L'.')));
    for (const wchar_t* r : reserved) if (stem == r) return false;
    return true;
}

static std::wstring Trim(const std::wstring& s) {
    size_t a = s.find_first_not_of(L" \t\r"), b = s.find_last_not_of(L" \t\r");
    return a == std::wstring::npos ? L"" : s.substr(a, b - a + 1);
}

RuleParse ParseRules(const std::wstring& text) {
    RuleParse out;
    size_t at = 0;
    int line = 0;
    while (at <= text.size()) {
        size_t end = text.find(L'\n', at);
        std::wstring l = Trim(text.substr(at, end == std::wstring::npos ? end : end - at));
        at = end == std::wstring::npos ? text.size() + 1 : end + 1;
        ++line;
        if (l.empty() || l[0] == L'#') continue;
        std::wstring where = L"Line " + std::to_wstring(line) + L": ";
        size_t arrow = l.find(L"=>");
        if (arrow == std::wstring::npos) { out.errors.push_back(where + L"use  pattern => Folder"); continue; }
        std::wstring pattern = Trim(l.substr(0, arrow)), folder = Trim(l.substr(arrow + 2));
        if (pattern.empty() || pattern.size() > 100) { out.errors.push_back(where + L"the pattern is empty or too long"); continue; }
        if (!ValidFolderName(folder)) { out.errors.push_back(where + L"\"" + folder + L"\" is not a valid folder name"); continue; }
        if (out.rules.size() >= 100) { out.errors.push_back(where + L"at most 100 rules"); continue; }
        bool wild = pattern.find_first_of(L"*?") != std::wstring::npos;
        if (!wild) pattern = pattern[0] == L'.' ? L"*" + pattern : L"*" + pattern + L"*";   // ".psd" = extension, "invoice" = anywhere in the name
        out.rules.push_back({ pattern, folder });
    }
    return out;
}

// ---------------------------------------------------------------- history

std::vector<Run> ListHistory(const std::wstring& dir) {
    std::vector<std::wstring> names;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(Join(dir, L"*.journal*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            std::wstring n = fd.cFileName;
            if (EndsWith(n, L".journal") || EndsWith(n, L".journal.undone")) names.push_back(n);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    std::sort(names.rbegin(), names.rend());
    std::vector<Run> runs;
    for (const auto& n : names) {
        if (runs.size() >= 200) break;
        Run r;
        r.path = Join(dir, n);
        r.undone = EndsWith(n, L".undone");
        std::vector<Move> moves;
        if (!ReadJournal(r.path, r.folder, moves) || moves.empty()) continue;
        r.count = moves.size();
        int y, mo, d, hh, mi, ss;
        if (swscanf(n.c_str(), L"%4d%2d%2d-%2d%2d%2d", &y, &mo, &d, &hh, &mi, &ss) == 6) {
            r.when.wYear = (WORD)y; r.when.wMonth = (WORD)mo; r.when.wDay = (WORD)d;
            r.when.wHour = (WORD)hh; r.when.wMinute = (WORD)mi; r.when.wSecond = (WORD)ss;
        }
        runs.push_back(r);
    }
    return runs;
}

}
