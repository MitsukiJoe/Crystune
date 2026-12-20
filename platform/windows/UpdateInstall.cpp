#include "UpdateInternal.h"
#include "AtomicFile.h"
#include "CrystuneVersion.h"

#include <windows.h>
#include <dpapi.h>
#include <winrt/base.h>
#include <array>
#include <cstring>
#include <type_traits>

namespace crystune::update {
namespace {
using Path = std::filesystem::path;

bool ordinary(const Path& path) {
    const DWORD flags = GetFileAttributesW(path.c_str());
    return flags != INVALID_FILE_ATTRIBUTES &&
        !(flags & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_READONLY));
}

bool localApp(const Path& app) {
    if (!app.is_absolute() || app.native().starts_with(L"\\\\") ||
        _wcsicmp(app.filename().c_str(), L"Crystune.exe") != 0) return false;
    const auto type = GetDriveTypeW(app.root_path().c_str());
    return (type == DRIVE_FIXED || type == DRIVE_REMOVABLE || type == DRIVE_RAMDISK) && ordinary(app);
}

Path receiptPath(const Path& app) {
    return Path(app.native() + L".update");
}

bool absent(const Path& file) {
    return GetFileAttributesW(file.c_str()) == INVALID_FILE_ATTRIBUTES &&
           GetLastError() == ERROR_FILE_NOT_FOUND;
}

std::string productVersion(const Path& path) {
    DWORD ignored = 0;
    const auto size = GetFileVersionInfoSizeW(path.c_str(), &ignored);
    if (!size || size > 1024 * 1024) return {};
    std::string info(size, '\0');
    if (!GetFileVersionInfoW(path.c_str(), 0, size, info.data())) return {};
    auto field = [&](const wchar_t* key) {
        void* value = nullptr;
        UINT length = 0;
        if (!VerQueryValueW(info.data(), key, &value, &length) || length < 2) return std::wstring{};
        return std::wstring(static_cast<const wchar_t*>(value), length - 1);
    };
    if (field(L"\\StringFileInfo\\040904b0\\ProductName") != L"Crystune" ||
        field(L"\\StringFileInfo\\040904b0\\OriginalFilename") != L"crystune.exe") return {};
    return winrt::to_string(field(L"\\StringFileInfo\\040904b0\\ProductVersion"));
}

bool validImage(const Path& path, std::string_view version) {
    DWORD kind = 0;
    return ordinary(path) && GetBinaryTypeW(path.c_str(), &kind) && kind == SCS_64BIT_BINARY &&
           productVersion(path) == version;
}

// Keep the verified image open without write/delete sharing through process
// creation. A failed comparison must never launch the file at this path.
winrt::file_handle verifiedImage(const Path& app, std::string_view bytes) {
    winrt::file_handle file(CreateFileW(app.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
        OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
    LARGE_INTEGER size{};
    if (!file || !GetFileSizeEx(file.get(), &size) ||
        size.QuadPart != static_cast<LONGLONG>(bytes.size())) return {};
    std::array<char, 32768> buffer;
    while (!bytes.empty()) {
        DWORD read = 0;
        if (!ReadFile(file.get(), buffer.data(), static_cast<DWORD>(buffer.size()), &read, nullptr) ||
            !read || read > bytes.size() || std::memcmp(buffer.data(), bytes.data(), read)) return {};
        bytes.remove_prefix(read);
    }
    return file;
}

std::optional<FileIdentity> identity(HANDLE file) {
    BY_HANDLE_FILE_INFORMATION info{};
    if (!file || !GetFileInformationByHandle(file, &info) ||
        (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) return {};
    const auto& stamp = info.ftLastWriteTime;
    return FileIdentity{info.dwVolumeSerialNumber,
        (uint64_t(info.nFileIndexHigh) << 32) | info.nFileIndexLow,
        (uint64_t(stamp.dwHighDateTime) << 32) | stamp.dwLowDateTime};
}

// A private, fixed-size receipt belongs to one replacement. Never interpret
// bytes read from disk as paths. All names stay next to this copy of the app.
struct Receipt {
    uint64_t format = 0x4352595354554e01ull;
    GUID token{};
    FileIdentity oldFile{};
    FileIdentity newFile{};
    uint64_t installed = 0;

    std::wstring id() const {
        wchar_t text[40]{};
        StringFromGUID2(token, text, std::size(text));
        return text;
    }
    Path backup(const Path& app) const { return app.native() + L"." + id() + L".previous"; }
    std::wstring eventName() const { return L"Local\\Crystune.Update.Ready." + id(); }
};
static_assert(std::is_trivially_copyable_v<Receipt> && sizeof(Receipt) == 80);

bool storeReceipt(HANDLE file, Receipt record) {
    DATA_BLOB data{sizeof(record), reinterpret_cast<BYTE*>(&record)}, sealed{};
    if (!CryptProtectData(&data, nullptr, nullptr, nullptr, nullptr,
                          CRYPTPROTECT_UI_FORBIDDEN, &sealed)) return false;
    DWORD count = 0;
    const bool ok = SetFilePointerEx(file, {}, nullptr, FILE_BEGIN) &&
        WriteFile(file, sealed.pbData, sealed.cbData, &count, nullptr) && count == sealed.cbData &&
        SetEndOfFile(file) && FlushFileBuffers(file);
    LocalFree(sealed.pbData);
    return ok;
}

std::optional<Receipt> loadReceipt(HANDLE file) {
    std::array<BYTE, 4096> bytes{};
    DWORD count = 0;
    if (!ReadFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &count, nullptr) ||
        !count || count == bytes.size()) return {};
    DATA_BLOB data{count, bytes.data()}, plain{};
    if (!CryptUnprotectData(&data, nullptr, nullptr, nullptr, nullptr,
                            CRYPTPROTECT_UI_FORBIDDEN, &plain)) return {};
    Receipt record;
    const bool validSize = plain.cbData == sizeof(record);
    if (validSize) std::memcpy(&record, plain.pbData, sizeof(record));
    LocalFree(plain.pbData);
    if (!validSize || record.format != Receipt{}.format || record.installed > 1 ||
        record.oldFile == record.newFile) return {};
    return record;
}

bool eraseOwned(HANDLE file) {
    FILE_DISPOSITION_INFO remove{TRUE};
    return SetFileInformationByHandle(file, FileDispositionInfo, &remove, sizeof(remove)) != FALSE;
}

// Hold the receipt exclusively and check file IDs on the actual handles used
// for deletion. A newly copied file at the old backup name must survive.
bool retireBackup(const Path& app, const GUID& token) {
    winrt::file_handle state(CreateFileW(receiptPath(app).c_str(), GENERIC_READ | DELETE,
        0, nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    if (!state) return GetLastError() == ERROR_FILE_NOT_FOUND;
    const auto record = loadReceipt(state.get());
    if (!record || !IsEqualGUID(record->token, token)) return true;
    winrt::file_handle current(CreateFileW(app.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ,
        nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    if (!current) return false;
    const auto running = identity(current.get());
    const auto path = record->backup(app);
    // A manual move back preserves the original file ID. Retire only the
    // receipt in that case, so a later update isn't blocked indefinitely.
    if (running == record->oldFile && absent(path)) return eraseOwned(state.get());
    if (record->installed != 1 || running != record->newFile) return true;
    winrt::file_handle old(CreateFileW(path.c_str(), GENERIC_READ | DELETE, FILE_SHARE_READ,
        nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    if (!old) {
        if (GetLastError() != ERROR_FILE_NOT_FOUND) return false;
    } else {
        if (identity(old.get()) != record->oldFile) return true;
        if (!eraseOwned(old.get())) return false;
        old.close();
    }
    return eraseOwned(state.get());
}

winrt::handle startProcess(const Path& app) {
    STARTUPINFOW startup{sizeof(startup)};
    PROCESS_INFORMATION child{};
    auto command = L"\"" + app.native() + L"\"";
    if (!CreateProcessW(app.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr,
                        app.parent_path().c_str(), &startup, &child)) return {};
    CloseHandle(child.hThread);
    return winrt::handle(child.hProcess);
}

// ReplaceFileW can leave the target missing on a partial failure. Restore
// only our original, never an unrelated image placed at either path.
InstallResult recover(const Path& app, const Path& backup, const Receipt& record, HANDLE state) {
    if (identify(app) == record.oldFile) {
        if (absent(backup)) eraseOwned(state);
        return {};
    }
    for (int attempt = 0; attempt < 10; ++attempt) {
        if (identify(backup) != record.oldFile) return {InstallStatus::RecoveryNeeded};
        const bool missing = absent(app);
        if (!missing && identify(app) != record.newFile) break;
        const DWORD flags = MOVEFILE_WRITE_THROUGH | (missing ? 0 : MOVEFILE_REPLACE_EXISTING);
        if (MoveFileExW(backup.c_str(), app.c_str(), flags)) {
            if (identify(app) != record.oldFile) return {InstallStatus::RecoveryNeeded};
            eraseOwned(state);
            return {InstallStatus::RolledBack};
        }
        const auto error = GetLastError();
        if (error != ERROR_SHARING_VIOLATION && error != ERROR_ACCESS_DENIED) break;
        Sleep(50);
    }
    // Keep the old file for manual recovery and report its exact path.
    return {InstallStatus::RecoveryNeeded, backup};
}
} // namespace

Path applicationPath() {
    std::wstring path(32768, L'\0');
    const auto length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (!length || length >= path.size()) return {};
    path.resize(length);
    return path;
}

std::optional<FileIdentity> identify(const Path& app) {
    winrt::file_handle file(CreateFileW(app.c_str(), FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    return file ? identity(file.get()) : std::nullopt;
}

void confirmStartup(const Path& app) {
    if (!localApp(app) || !ordinary(receiptPath(app)) ||
        productVersion(app) != CRYSTUNE_VERSION_TEXT) return;
    GUID token{};
    {
        // The parent holds the receipt across the restart. Read its transaction
        // ID without granting another writer access, and acknowledge only the
        // replacement that actually reached the player's message loop.
        winrt::file_handle state(CreateFileW(receiptPath(app).c_str(), GENERIC_READ,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
            FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
        if (!state) return;
        const auto record = loadReceipt(state.get());
        if (!record) return;
        token = record->token;
        const auto running = identify(app);
        if (running != record->newFile) {
            if (running != record->oldFile || !absent(record->backup(app))) return;
        } else if (!record->installed) {
            // Only the exact child that the updater started may acknowledge
            // the transaction. It can paint before CreateProcessW returns.
            const auto name = record->eventName() + L"." + std::to_wstring(GetCurrentProcessId());
            winrt::handle ready;
            for (int i = 0; i < 25; ++i) {
                ready.attach(OpenEventW(EVENT_MODIFY_STATE, FALSE, name.c_str()));
                if (ready || GetLastError() != ERROR_FILE_NOT_FOUND) break;
                Sleep(10);
            }
            if (!ready || !SetEvent(ready.get())) return;
        }
    }
    // The old image can remain mapped until the previous process exits.
    for (int i = 0; i < 30 && !retireBackup(app, token); ++i) Sleep(100);
}

bool canReplace(const Path& app, std::optional<FileIdentity> expected) {
    if (!localApp(app) || productVersion(app) != CRYSTUNE_VERSION_TEXT ||
        (expected && identify(app) != expected) || !absent(receiptPath(app))) return false;
    winrt::file_handle target(CreateFileW(app.c_str(), DELETE | GENERIC_READ,
        FILE_SHARE_DELETE | FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    if (!target) return false;
    // Check directory write permission without touching the current program.
    AtomicFile probe(app);
    return !probe.temporary().empty();
}

bool relaunchOriginal(const Path& app, FileIdentity expected) {
    winrt::file_handle current(CreateFileW(app.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
        OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    return current && identity(current.get()) == expected && startProcess(app);
}

bool launchAndWait(const Path& app, const std::wstring& eventName, uint32_t timeout) {
    auto child = startProcess(app);
    if (!child) return false;
    const auto name = eventName + L"." + std::to_wstring(GetProcessId(child.get()));
    winrt::handle ready(CreateEventW(nullptr, TRUE, FALSE, name.c_str()));
    if (!ready || GetLastError() == ERROR_ALREADY_EXISTS) return false;
    HANDLE events[] = {child.get(), ready.get()};
    // An early exit wins if both handles are signalled. Wait briefly after
    // readiness as well to catch failures just after the first paint.
    return WaitForMultipleObjects(2, events, FALSE, timeout) == WAIT_OBJECT_0 + 1 &&
           WaitForSingleObject(child.get(), 300) == WAIT_TIMEOUT;
}

InstallResult install(const Path& app, std::string_view bytes, std::string_view version, bool restart,
                      std::optional<FileIdentity> expected, Start start, uint32_t timeout) {
    if (bytes.empty() || !canReplace(app, expected)) return {};
    AtomicFile staged(app);
    if (!staged.write(bytes) || !staged.seal() || !validImage(staged.temporary(), version)) return {};
    const auto original = identify(app), replacement = identify(staged.temporary());
    if (!original || !replacement || (expected && original != expected)) return {};
    Receipt record;
    record.oldFile = *original;
    record.newFile = *replacement;
    if (FAILED(CoCreateGuid(&record.token))) return {};
    const auto backup = record.backup(app);
    if (!canReplace(app, original) || !absent(backup)) return {};
    winrt::file_handle state(CreateFileW(receiptPath(app).c_str(), GENERIC_READ | GENERIC_WRITE | DELETE,
        FILE_SHARE_READ, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!state) return {};
    if (!storeReceipt(state.get(), record) || identify(app) != original || !absent(backup)) {
        eraseOwned(state.get());
        return {};
    }
    if (!ReplaceFileW(app.c_str(), staged.temporary().c_str(), backup.c_str(), 0, nullptr, nullptr)) {
        return recover(app, backup, record, state.get());
    }
    try {
        auto verified = verifiedImage(app, bytes);
        if (verified && identity(verified.get()) == replacement && identify(backup) == original &&
            (!restart || start(app, record.eventName(), timeout))) {
            record.installed = 1;
            if (!storeReceipt(state.get(), record)) return {InstallStatus::RecoveryNeeded, backup};
            return {InstallStatus::Installed};
        }
    } catch (...) {
        // Even a failed allocation during launch must take the recovery path.
    }
    return recover(app, backup, record, state.get());
}
} // namespace crystune::update
