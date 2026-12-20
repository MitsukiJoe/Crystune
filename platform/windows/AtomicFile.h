#pragma once

#include <windows.h>
#include <objbase.h>

#include <algorithm>
#include <filesystem>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>

namespace crystune {

// Write a sibling so the final rename stays on the same volume. CREATE_NEW
// prevents a collision from truncating a file we do not own. On every failure
// path only the newly created temporary file is eligible for deletion.
class AtomicFile final {
public:
    explicit AtomicFile(const std::filesystem::path& destination) : destination_(destination) {
        GUID id{};
        wchar_t name[40]{};
        if (FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id, name, std::size(name))) return;
        auto path = destination.parent_path() / (std::wstring(name) + L".tmp");
        file_ = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                            FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file_ != INVALID_HANDLE_VALUE) temporary_ = std::move(path);
    }

    AtomicFile(const AtomicFile&) = delete;
    AtomicFile& operator=(const AtomicFile&) = delete;

    ~AtomicFile() {
        if (file_ != INVALID_HANDLE_VALUE) CloseHandle(file_);
        if (!temporary_.empty()) DeleteFileW(temporary_.c_str());
    }

    bool write(std::string_view bytes) {
        if (file_ == INVALID_HANDLE_VALUE) return false;
        while (!bytes.empty()) {
            const auto count = static_cast<DWORD>((std::min)(bytes.size(), size_t{1 << 20}));
            DWORD written = 0;
            if (!WriteFile(file_, bytes.data(), count, &written, nullptr) || !written) return false;
            bytes.remove_prefix(written);
        }
        return true;
    }

    // A portable update must validate the complete PE and use ReplaceFile
    // with a rollback copy. Keep ownership of the sibling until it is moved.
    const std::filesystem::path& temporary() const { return temporary_; }

    bool seal() {
        if (file_ == INVALID_HANDLE_VALUE || !FlushFileBuffers(file_)) return false;
        const bool closed = CloseHandle(file_) != FALSE;
        file_ = INVALID_HANDLE_VALUE;
        return closed;
    }

    bool commit() {
        if (!seal() || !MoveFileExW(temporary_.c_str(), destination_.c_str(),
                                   MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            return false;
        }
        temporary_.clear();
        return true;
    }

private:
    std::filesystem::path destination_;
    std::filesystem::path temporary_;
    HANDLE file_ = INVALID_HANDLE_VALUE;
};

}  // namespace crystune
