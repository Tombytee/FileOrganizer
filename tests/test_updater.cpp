#include "../src/updater.h"
#include <cstdio>
using namespace up;
static int failures = 0, checks = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++failures; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

int wmain(int argc, wchar_t** argv) {
    CHECK(Newer(L"1.2.0", L"1.1.0")); CHECK(Newer(L"v1.10.0", L"1.9.2")); CHECK(!Newer(L"1.2.0", L"1.2.0"));
    CHECK(!Newer(L"1.1.9", L"1.2.0")); CHECK(Newer(L"2", L"1.99.99")); CHECK(!Newer(L"garbage", L"1.0.0")); CHECK(Newer(L"1.2.0.1", L"1.2.0"));
    CHECK(Sha256Hex("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(Sha256Hex("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");

    const char* good = R"({"tag_name": "v1.3.0", "body": "x", "assets": [
      {"name":"FileOrganizer-Setup.exe.sha256","browser_download_url":"https://github.com/me/app/releases/download/v1.3.0/FileOrganizer-Setup.exe.sha256"},
      {"name":"FileOrganizer-Setup.exe","browser_download_url": "https://github.com/me/app/releases/download/v1.3.0/FileOrganizer-Setup.exe"}]})";
    Info i;
    CHECK(ParseRelease(good, L"me/app", i)); CHECK(i.version == L"1.3.0");
    CHECK(i.exeUrl == L"https://github.com/me/app/releases/download/v1.3.0/FileOrganizer-Setup.exe");
    CHECK(i.hashUrl == L"https://github.com/me/app/releases/download/v1.3.0/FileOrganizer-Setup.exe.sha256");
    // links to other repositories or hosts are ignored
    const char* evil = R"({"tag_name":"v9.0.0","assets":[{"browser_download_url":"https://evil.example/me/app/releases/download/v9/FileOrganizer-Setup.exe"},
      {"browser_download_url":"https://github.com/other/app/releases/download/v9/FileOrganizer-Setup.exe"}]})";
    CHECK(ParseRelease(evil, L"me/app", i)); CHECK(i.exeUrl.empty());
    CHECK(!ParseRelease("<html>rate limited</html>", L"me/app", i));
    CHECK(!ParseRelease("{\"message\":\"Not Found\"}", L"me/app", i));
    CHECK(Check(L"", L"1.0.0").error.size() > 0);

    // against a local fake release server (argv[1] = "scenario"), API address comes from FILEORG_UPDATE_API
    if (argc > 1) {
        std::wstring scenario = argv[1];
        Info c = Check(L"me/app", L"1.1.0");
        if (scenario == L"newer") {
            CHECK(c.ok); CHECK(c.newer); CHECK(c.version == L"1.3.0");
            std::wstring path, err;
            CHECK(Download(c, L"me/app", L"C:\\fo_update_test", path, err)); if (!err.empty()) wprintf(L"err: %ls\n", err.c_str());
            CHECK(GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES);
        } else if (scenario == L"same") { CHECK(c.ok); CHECK(!c.newer); }
        else if (scenario == L"badhash") {
            CHECK(c.ok); CHECK(c.newer);
            std::wstring path, err;
            CHECK(!Download(c, L"me/app", L"C:\\fo_update_test", path, err)); CHECK(err.find(L"corrupted") != std::wstring::npos);
            CHECK(path.empty());
        } else if (scenario == L"notfound") { CHECK(!c.ok); CHECK(c.error == L"No release was found"); }
        else if (scenario == L"nohash") { CHECK(!c.ok); }
    }
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
