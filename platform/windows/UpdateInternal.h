#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>

namespace crystune::update {
inline constexpr size_t kMaxDownload = 32 * 1024 * 1024;
struct Release {
    std::string version;
    std::string digest;
    size_t size = 0;
    bool preview = false;

    std::string filename() const;
    std::string path() const;
    std::string url() const;
};

bool newer(std::string_view candidate, std::string_view current);
std::optional<Release> findRelease(std::string_view json, std::string_view current, bool previews);
bool verifyDownload(const Release& release, std::string_view zip, std::string_view checksum,
                    std::string_view signature);
std::string readExecutable(std::string_view zip, std::string_view version);
bool validAssetRedirect(std::wstring_view url);
std::string stableVersion(std::string_view redirect, std::string_view current);
std::string publicDigest(std::string_view assets, std::string_view version);
std::optional<Release> checkPublicReleases(std::string_view current, bool previews,
                                           std::stop_token stop = {});
std::optional<Release> checkOnline(std::string_view current, bool previews, std::stop_token stop = {});
std::string download(const Release& release, std::stop_token stop = {});

std::filesystem::path applicationPath();
struct FileIdentity {
    uint64_t volume;
    uint64_t id;
    uint64_t modified;
    bool operator==(const FileIdentity&) const = default;
};
std::optional<FileIdentity> identify(const std::filesystem::path& app);
bool canReplace(const std::filesystem::path& app, std::optional<FileIdentity> expected = {});
void confirmStartup(const std::filesystem::path& app);
enum class InstallStatus { Skipped, Installed, Failed, RolledBack, RecoveryNeeded };
struct InstallResult {
    InstallStatus status = InstallStatus::Failed;
    std::filesystem::path backup;
    explicit operator bool() const {
        return status == InstallStatus::Installed || status == InstallStatus::Skipped;
    }
};
bool relaunchOriginal(const std::filesystem::path& app, FileIdentity expected);
using Start = bool (*)(const std::filesystem::path&, const std::wstring&, uint32_t);
bool launchAndWait(const std::filesystem::path& app, const std::wstring& eventName, uint32_t timeout);
InstallResult install(const std::filesystem::path& app, std::string_view bytes, std::string_view version,
                      bool restart, std::optional<FileIdentity> expected = {},
                      Start start = launchAndWait, uint32_t timeout = 15000);
} // namespace crystune::update
