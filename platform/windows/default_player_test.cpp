#include <windows.h>
#include <shlwapi.h>

#include "DefaultPlayer.h"
#include "UpdateInternal.h"
#include "TestChecks.h"

#include <filesystem>
#include <set>
#include <string>
#include <vector>

namespace {
namespace fs = std::filesystem;

std::wstring shellValue(HKEY key, ASSOCSTR field) {
    wchar_t text[1024]{};
    DWORD size = ARRAYSIZE(text);
    CHECK(AssocQueryStringByKeyW(ASSOCF_NONE, field, key, nullptr, text, &size) == S_OK);
    return text;
}

std::wstring value(HKEY root, const wchar_t* key, const wchar_t* name = nullptr) {
    wchar_t text[1024]{};
    DWORD size = sizeof(text);
    CHECK(RegGetValueW(root, key, name, RRF_RT_REG_SZ, nullptr, text, &size) == ERROR_SUCCESS);
    return text;
}

void checkSettingsLink() {
    using crystune::defaults::openSettings;
    std::vector<std::wstring> calls;
    auto first = [&](const wchar_t* uri) {
        calls.emplace_back(uri);
        return true;
    };
    CHECK(openSettings(first));
    CHECK(calls.size() == 1 && calls.front() == L"ms-settings:defaultapps?registeredAppUser=Crystune");
    calls.clear();
    CHECK(openSettings([&](const wchar_t* uri) {
        calls.emplace_back(uri);
        return calls.size() == 2;
    }));
    CHECK(calls.size() == 2 && calls.back() == L"ms-settings:defaultapps");
    CHECK(!openSettings([](const wchar_t*) { return false; }));
}

void checkEffectiveAssociations() {
    using namespace crystune::defaults;
    const fs::path exe = LR"(D:\音乐 Player\Crystune.exe)";
    std::set<std::wstring> queried;
    // "Open with" and registered ProgIDs can both target the current copy.
    // Conversely, an older portable copy can have exactly the same filename.
    const auto partial = queryAssociations(exe, [&](const wchar_t* ext, wchar_t* out, DWORD* size) -> HRESULT {
        CHECK(queried.emplace(ext).second);
        const std::wstring type(ext);
        if (type == L".cue") return HRESULT_FROM_WIN32(ERROR_NO_ASSOCIATION);
        const auto* path = type == L".flac" || type == L".mp+" || type == L".m3u8"
            ? LR"(d:\音乐 player\CRYSTUNE.EXE)" : LR"(C:\old\Crystune.exe)";
        CHECK(wcscpy_s(out, *size, path) == 0);
        *size = static_cast<DWORD>(wcslen(path) + 1);
        return S_OK;
    });
    CHECK(queried.size() == std::size(kExtensions));
    CHECK(!queried.contains(L".mp4") && !queried.contains(L".mpp"));
    CHECK(partial.count() == 3 && !partial.complete());
    CHECK(partial.count(AssociationState::Unknown) == 0);
    CHECK(partial.formats.back() == AssociationState::Other);
}

void checkInconclusiveAssociations() {
    using namespace crystune::defaults;
    const fs::path exe = L"D:\\" + std::wstring(160, L'x') + L"\\" +
                         std::wstring(120, L'y') + L"\\Crystune.exe";
    const auto result = queryAssociations(exe, [&](const wchar_t* ext, wchar_t* out, DWORD* size) -> HRESULT {
        CHECK(*size > exe.native().size());
        CHECK(wcscpy_s(out, *size, exe.c_str()) == 0);
        *size = static_cast<DWORD>(exe.native().size() + 1);
        const std::wstring type(ext);
        if (type == L".ogg") return E_ACCESSDENIED;
        if (type == L".mp3") return S_FALSE;
        if (type == L".aac") return E_POINTER;
        if (type == L".flac") out[0] = L'\0';
        if (type == L".m3u") *size = MAX_PATH;
        return S_OK;
    });
    CHECK(!result.complete());
    CHECK(result.count(AssociationState::Unknown) == 5);
    CHECK(result.count() + 5 == result.formats.size());
    CHECK(queryAssociations({}).count(AssociationState::Unknown) == std::size(kExtensions));
    // GetModuleFileNameW can retain the extended drive prefix even if the
    // Shell resolves a normal path, or vice versa. Compare without disk I/O.
    const fs::path extended = L"\\\\?\\" + exe.native();
    const auto resolvePath = [](const fs::path& path) {
        return [path](const wchar_t*, wchar_t* out, DWORD* size) {
            CHECK(wcscpy_s(out, *size, path.c_str()) == 0);
            *size = static_cast<DWORD>(path.native().size() + 1);
            return S_OK;
        };
    };
    CHECK(queryAssociations(extended, resolvePath(exe)).complete());
    CHECK(queryAssociations(exe, resolvePath(extended)).complete());
    CHECK(queryAssociations(exe, resolvePath(L"Crystune.exe")).count() == 0);
    // A made-up extension should not inherit the generic unknown-file handler.
    wchar_t out[MAX_PATH]{};
    DWORD size = ARRAYSIZE(out);
    CHECK(queryExecutable(L".crystune-unassigned-59fa065f", out, &size) ==
          HRESULT_FROM_WIN32(ERROR_NO_ASSOCIATION));
}
}  // namespace

int main() {
    CHECK(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
    checkSettingsLink();
    checkEffectiveAssociations();
    checkInconclusiveAssociations();
    // Use a private application hive. Never register the test executable with the desktop.
    const auto dir = fs::temp_directory_path() /
        (L"crystune-default-音乐 Player-" + std::to_wstring(GetCurrentProcessId()) +
         L"-" + std::to_wstring(GetTickCount64()));
    CHECK(fs::create_directory(dir));
    HKEY hive = nullptr;
    CHECK(RegLoadAppKeyW((dir / "test.hiv").c_str(), &hive, KEY_ALL_ACCESS,
                         REG_PROCESS_APPKEY, 0) == ERROR_SUCCESS);
    const auto exe = dir / "Crystune.exe";
    fs::copy_file(crystune::update::applicationPath(), exe);
    const wchar_t* ownKey = L"Software\\Classes\\Applications\\Crystune.exe\\shell\\open\\command";
    const wchar_t* extension = L"Software\\Classes\\.flac";
    constexpr wchar_t existing[] = L"Existing registration";
    for (auto key : {ownKey, extension}) {
        CHECK(RegSetKeyValueW(hive, key, nullptr, REG_SZ, existing, sizeof(existing)) == ERROR_SUCCESS);
    }
    CHECK(!crystune::defaults::registerPlayer(hive, L"Crystune.exe", false));
    CHECK(!crystune::defaults::registerPlayer(hive, dir / "missing.exe", false));
    CHECK(!crystune::defaults::registerPlayer(hive, dir / "test.hiv", false));
    CHECK(!crystune::defaults::registerPlayer(hive, LR"(\\server\share\Crystune.exe)", false));
    const auto ambiguous = dir / "player%1.exe";
    fs::copy_file(exe, ambiguous);
    CHECK(!crystune::defaults::registerPlayer(hive, ambiguous, false));
    DWORD length = 0;
    CHECK(RegGetValueW(hive, L"Software\\RegisteredApplications", L"Crystune", RRF_RT_REG_SZ,
                       nullptr, nullptr, &length) == ERROR_FILE_NOT_FOUND);
    CHECK(crystune::defaults::registerPlayer(hive, exe, true));
    CHECK(value(hive, L"Software\\RegisteredApplications", L"Crystune") ==
          L"Software\\Crystune\\Capabilities");
    CHECK(value(hive, L"Software\\Crystune\\Capabilities", L"ApplicationName") == L"Crystune");
    const auto id = value(hive, L"Software\\Crystune\\Capabilities\\FileAssociations", L".flac");
    CHECK(id.starts_with(L"Crystune."));
    const auto command = L"Software\\Classes\\" + id + L"\\shell\\open\\command";
    CHECK(value(hive, command.c_str()) == L"\"" + exe.native() + L"\" \"%1\"");
    // A portable copy can move or be renamed. Repeating the action must keep
    // the chosen ProgIDs stable while pointing them to the current copy.
    const auto moved = dir / L"音乐 & Player.exe";
    fs::rename(exe, moved);
    CHECK(crystune::defaults::registerPlayer(hive, moved, false));
    CHECK(crystune::defaults::registerPlayer(hive, moved, false));
    CHECK(value(hive, command.c_str()) == L"\"" + moved.native() + L"\" \"%1\"");
    CHECK(value(hive, ownKey) == existing && value(hive, extension) == existing);
    HKEY key = nullptr;
    CHECK(RegOpenKeyExW(hive, L"Software\\Microsoft", 0, KEY_READ, &key) == ERROR_FILE_NOT_FOUND);
    const auto types = L"Software\\Crystune\\Capabilities\\FileAssociations";
    // Ask the real Shell to resolve the command inside our private hive. It
    // must keep the executable intact even with whitespace and an ampersand.
    const auto progKey = L"Software\\Classes\\" + id;
    CHECK(RegOpenKeyExW(hive, progKey.c_str(), 0, KEY_READ, &key) == ERROR_SUCCESS);
    CHECK(shellValue(key, ASSOCSTR_COMMAND) == value(hive, command.c_str()));
    CHECK(shellValue(key, ASSOCSTR_EXECUTABLE) == moved.native());
    CHECK(shellValue(key, ASSOCSTR_FRIENDLYAPPNAME) == L"Crystune");
    // Resolve all types using the same real Shell command, isolated from the
    // user's desktop. Registration alone must not count a different copy.
    const auto resolve = [key](const wchar_t*, wchar_t* out, DWORD* size) {
        return AssocQueryStringByKeyW(ASSOCF_NOTRUNCATE | ASSOCF_NOFIXUPS,
                                      ASSOCSTR_EXECUTABLE, key, nullptr, out, size);
    };
    CHECK(crystune::defaults::queryAssociations(moved, resolve).complete());
    CHECK(crystune::defaults::queryAssociations(exe, resolve).count() == 0);
    CHECK(RegCloseKey(key) == ERROR_SUCCESS);
    CHECK(RegOpenKeyExW(hive, types, 0, KEY_READ, &key) == ERROR_SUCCESS);
    DWORD count = 0;
    CHECK(RegQueryInfoKeyW(key, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &count,
                           nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS);
    CHECK(count == std::size(crystune::defaults::kExtensions));
    CHECK(RegCloseKey(key) == ERROR_SUCCESS);
    std::set<std::wstring> ids;
    for (auto ext : crystune::defaults::kExtensions) {
        const auto progId = value(hive, types, ext);
        CHECK(progId.starts_with(L"Crystune.") && ids.insert(progId).second);
        const auto base = L"Software\\Classes\\" + progId;
        CHECK(value(hive, (base + L"\\Application").c_str(), L"ApplicationName") == L"Crystune");
        CHECK(value(hive, (base + L"\\DefaultIcon").c_str()) == L"\"" + moved.native() + L"\",0");
        CHECK(value(hive, (base + L"\\shell\\open\\command").c_str()) ==
              L"\"" + moved.native() + L"\" \"%1\"");
    }
    for (auto ext : {L".mp3", L".flac", L".m4a", L".m3u", L".m3u8", L".cue", L".wav", L".wma"})
        CHECK(!value(hive, types, ext).empty());
    for (auto ext : {L".mp4", L".mkv", L".webm", L".asf", L".mpp", L".lnk", L".exe", L".url"})
        CHECK(RegGetValueW(hive, types, ext, RRF_RT_REG_SZ, nullptr, nullptr, &length) ==
              ERROR_FILE_NOT_FOUND);
    CHECK(RegCloseKey(hive) == ERROR_SUCCESS);
    CoUninitialize();
    for (auto const& file : fs::directory_iterator(dir)) {
        CHECK(file.is_regular_file());
        CHECK(fs::remove(file.path()));
    }
    CHECK(fs::remove(dir));
}
