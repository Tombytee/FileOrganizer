// Update check against GitHub Releases. Only talks to the network when asked to; the rest of the app is fully offline.
#pragma once
#include <windows.h>
#include <string>

namespace up {

struct Info {
    bool ok = false;            // the check itself worked
    bool newer = false;         // a newer release than `current` exists
    std::wstring error;
    std::wstring version;       // "1.2.0"
    std::wstring exeUrl, hashUrl;
};

bool Newer(const std::wstring& candidate, const std::wstring& current);   // "v1.10.0" > "1.9.2"
// Reads the JSON of GET /repos/{repo}/releases/latest. Asset links must point at that repository's own releases.
bool ParseRelease(const std::string& json, const std::wstring& repo, Info& out);
std::string Sha256Hex(const std::string& data);
Info Check(const std::wstring& repo, const std::wstring& current);
// Downloads the installer to `dir`, verifies its SHA-256 against the published hash, returns the file path.
bool Download(const Info& info, const std::wstring& repo, const std::wstring& dir, std::wstring& path, std::wstring& error);

}
