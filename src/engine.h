// File Organizer engine. No UI code here; everything that touches user files lives in engine.cpp.
#pragma once
#include <windows.h>
#include <atomic>
#include <functional>
#include <string>
#include <vector>

namespace fo {

enum Category { Images, Videos, Music, Documents, Software, Archives, WebFiles, Code, Fonts, Design, Others, CategoryCount };
const wchar_t* CategoryName(int c);

// "pattern => Folder": files whose name matches go to Folder instead of their normal category.
struct Rule { std::wstring pattern, folder; };
struct Options { bool includeShortcuts = false; bool byMonth = false; std::vector<Rule> rules; };

struct Item {
    std::wstring name;
    unsigned long long size = 0;
    int category = Others;
    std::wstring skipReason;   // non-empty: the file stays where it is
    std::wstring month;        // "2026-12" when sorting by month, otherwise empty
    std::wstring folder;       // folder chosen by a custom rule; empty = the category folder
};

struct Scan {
    std::wstring folder;
    std::vector<Item> items;   // files only; folders are never listed or touched
    int folders = 0;
    std::wstring error;        // non-empty: scan failed or folder is protected
    std::wstring warning;      // folder looks like a program or project
};

enum class Status { Moved, Skipped, Failed };
struct Entry { std::wstring name; Status status; std::wstring detail; };

struct Result {
    std::vector<Entry> entries;
    int moved = 0, skipped = 0, failed = 0, renamed = 0;
    bool cancelled = false;
    bool journalOk = true;
};

using Progress = std::function<void(size_t done, size_t total, const std::wstring& name)>;

int CategoryFor(const std::wstring& fileName);
std::wstring NumberedName(const std::wstring& fileName, int n);
std::wstring Join(const std::wstring& dir, const std::wstring& name);
std::wstring LongPath(const std::wstring& p);
std::wstring ProtectedReason(const std::wstring& folder);
std::wstring ErrorText(DWORD code);

Scan ScanFolder(const std::wstring& folder, const Options& opt);
// Moves exactly the files in `scan`. Never deletes, never overwrites. journalPath may be empty.
Result Organize(const Scan& scan, const std::wstring& journalPath, const Progress& progress, const std::atomic<bool>* cancel);
// Puts files listed in a journal back where they were. Never overwrites.
Result Undo(const std::wstring& journalPath, const Progress& progress, const std::atomic<bool>* cancel);
struct Move { std::wstring original, moved, stamp; };   // stamp = size and modified time
struct RuleParse { std::vector<Rule> rules; std::vector<std::wstring> errors; };
RuleParse ParseRules(const std::wstring& text);                      // one rule per line, "#" starts a comment
bool WildcardMatch(const std::wstring& pattern, const std::wstring& name);   // * and ?, case-insensitive
bool ValidFolderName(const std::wstring& name);

struct Run { std::wstring path, folder; SYSTEMTIME when{}; size_t count = 0; bool undone = false; };
std::vector<Run> ListHistory(const std::wstring& dir);              // newest first; runs that moved nothing are left out
bool ReadJournal(const std::wstring& journalPath, std::wstring& folder, std::vector<Move>& moves);

}
