#pragma once

#include <windows.h>
#include <shlwapi.h>
#include <algorithm>
#include <array>
#include <filesystem>
#include <string>
#include <string_view>

namespace crystune::defaults {

// Windows 11 can deep-link to a registered per-user app. Older builds may
// open the generic page directly or decline the app-specific URI.
template<class Launch>
bool openSettings(Launch launch) {
    return launch(L"ms-settings:defaultapps?registeredAppUser=Crystune") ||
           launch(L"ms-settings:defaultapps");
}

// The Open dialog also accepts shortcuts, common video containers and .mpp
// (shared with Microsoft Project). Do not advertise these as music defaults.
inline constexpr const wchar_t* kExtensions[] = {
    L".mp1", L".mp2", L".mp3", L".m4a", L".aac", L".flac", L".wav", L".wave",
    L".ogg", L".oga", L".opus", L".aiff", L".aif", L".caf", L".mka", L".wma",
    L".tta", L".wv", L".ape", L".mpc", L".mp+", L".m3u", L".m3u8", L".cue",
};

enum class AssociationState { Unknown, Other, Current };

struct AssociationStatus {
    std::array<AssociationState, std::size(kExtensions)> formats{};

    size_t count(AssociationState state = AssociationState::Current) const {
        return static_cast<size_t>(std::count(formats.begin(), formats.end(), state));
    }
    bool complete() const { return count() == formats.size(); }
};

// Resolve the user's effective handler, including choices made via "Open with".
// Never ask the Shell to repair a registration or fall back to an unknown file.
inline HRESULT queryExecutable(const wchar_t* ext, wchar_t* path, DWORD* size) {
    return AssocQueryStringW(ASSOCF_NOTRUNCATE | ASSOCF_NOFIXUPS | ASSOCF_INIT_IGNOREUNKNOWN,
                             ASSOCSTR_EXECUTABLE, ext, nullptr, path, size);
}

inline const wchar_t* comparablePath(std::wstring_view path) {
    // Ignore the extended prefix only for drive-absolute paths. Do not resolve
    // links, expand environment variables or open the handler on disk.
    if (path.size() >= 7 && path.starts_with(L"\\\\?\\") && path[5] == L':' &&
        path[6] == L'\\') path.remove_prefix(4);
    return path.data();
}

template<class Query = decltype(&queryExecutable)>
AssociationStatus queryAssociations(const std::filesystem::path& exe, Query query = queryExecutable) {
    AssociationStatus result;
    if (!exe.is_absolute()) return result;
    // Reuse one long-path buffer on the worker. Only keep the outcome for each
    // type, never another application's path. A ProgID or basename alone cannot
    // distinguish this portable copy from a previous location.
    std::wstring path(32768, L'\0');
    const auto* current = comparablePath(exe.native());
    for (size_t i = 0; i < result.formats.size(); ++i) {
        path[0] = L'\0';
        DWORD size = static_cast<DWORD>(path.size());
        const auto hr = query(kExtensions[i], path.data(), &size);
        if (hr == HRESULT_FROM_WIN32(ERROR_NO_ASSOCIATION)) {
            result.formats[i] = AssociationState::Other;
        } else if (hr == S_OK && size > 1 && size <= path.size() &&
                   path.find(L'\0') == size - 1) {
            // The reported length includes the terminator. Leave incomplete
            // answers Unknown instead of claiming the type is unassociated.
            const auto* handler = comparablePath(std::wstring_view(path.data(), size - 1));
            result.formats[i] = CompareStringOrdinal(current, -1, handler, -1, TRUE) == CSTR_EQUAL
                ? AssociationState::Current : AssociationState::Other;
        }
    }
    return result;
}

// Register a *candidate* for the current user. Do not write extension defaults,
// Explorer's UserChoice, or the shared Applications\<exe> entry. A private hive
// can be supplied by tests without changing the user's desktop associations.
inline bool registerPlayer(HKEY user, const std::filesystem::path& exe, bool chinese) {
    const auto& path = exe.native();
    // The Shell expands %1 in the command template. A path containing its own
    // placeholder must not change which executable receives the selected file.
    if (!exe.is_absolute() || path.starts_with(L"\\\\") ||
        path.find_first_of(L"\"%\r\n") != path.npos || path.find(L'\0') != path.npos ||
        _wcsicmp(exe.extension().c_str(), L".exe") != 0) return false;
    const auto drive = GetDriveTypeW(exe.root_path().c_str());
    if (drive != DRIVE_FIXED && drive != DRIVE_REMOVABLE && drive != DRIVE_RAMDISK) return false;
    const DWORD attributes = GetFileAttributesW(exe.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES ||
        (attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) return false;

    const auto set = [user](const std::wstring& key, const wchar_t* name, const std::wstring& text) {
        return RegSetKeyValueW(user, key.c_str(), name, REG_SZ, text.c_str(),
                               static_cast<DWORD>((text.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
    };
    const std::wstring capabilities = L"Software\\Crystune\\Capabilities";
    const auto associations = capabilities + L"\\FileAssociations";
    const auto quoted = L"\"" + path + L"\"";
    const auto command = quoted + L" \"%1\"";
    const auto icon = quoted + L",0";
    const auto description = chinese ? L"播放本地音乐、播放列表和 CUE 文件"
                                     : L"Play local music, playlists and CUE sheets";
    if (!set(capabilities, L"ApplicationName", L"Crystune") ||
        !set(capabilities, L"ApplicationDescription", description) ||
        !set(capabilities, L"ApplicationIcon", icon)) return false;

    // Keep file type labels distinct in Explorer. Stable ProgIDs let a second
    // click repair the paths after the portable folder has been moved.
    for (const auto* ext : kExtensions) {
        const std::wstring suffix = ext + 1;
        const auto id = L"Crystune.File." + (suffix == L"mp+" ? L"mpplus" : suffix);
        const auto key = L"Software\\Classes\\" + id;
        auto label = suffix;
        for (auto& c : label) {
            if (c >= L'a' && c <= L'z') c -= L'a' - L'A';
        }
        if (!set(key, nullptr, label + (chinese ? L" 文件" : L" File")) ||
            !set(key + L"\\Application", L"ApplicationName", L"Crystune") ||
            !set(key + L"\\DefaultIcon", nullptr, icon) ||
            !set(key + L"\\shell\\open\\command", nullptr, command) ||
            !set(associations, ext, id)) return false;
    }
    // Publish the capabilities only after the entire first registration succeeded.
    return set(L"Software\\RegisteredApplications", L"Crystune", capabilities);
}

}  // namespace crystune::defaults
