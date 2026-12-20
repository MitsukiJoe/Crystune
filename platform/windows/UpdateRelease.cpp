#include "UpdateInternal.h"
#include "CrystuneVersion.h"

#include <windows.h>
#include <bcrypt.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>

#include <algorithm>
#include <array>
#include <charconv>

extern "C" bool crystune_read_update_exe(const void*, size_t, const char*, size_t, void*,
                                         bool (*)(void*, const void*, size_t));

namespace crystune::update {
namespace {
using namespace winrt::Windows::Data::Json;

struct Version {
    std::array<unsigned, 3> parts{};
    std::string_view suffix;
};

std::string_view takePart(std::string_view& value, char separator) {
    const auto at = value.find(separator);
    const auto part = value.substr(0, at);
    value.remove_prefix(at == value.npos ? value.size() : at + 1);
    return part;
}

std::optional<Version> parseVersion(std::string_view value) {
    if (value.empty() || value.size() > 64 || value.back() == '-') return {};
    auto base = takePart(value, '-');
    Version result;
    if (std::count(base.begin(), base.end(), '.') != 2) return {};
    for (auto& number : result.parts) {
        const auto part = takePart(base, '.');
        if (part.empty() || (part.size() > 1 && part.front() == '0')) return {};
        const auto end = part.data() + part.size();
        auto parsed = std::from_chars(part.data(), end, number);
        if (parsed.ec != std::errc{} || parsed.ptr != end || number > 65535) return {};
    }
    if (value.starts_with('.') || value.ends_with('.') || value.find("..") != value.npos ||
        value.find_first_not_of("0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ.-")
            != value.npos) return {};
    result.suffix = value;
    while (!value.empty()) {
        const auto part = takePart(value, '.');
        if (part.size() > 1 && part.front() == '0' &&
            part.find_first_not_of("0123456789") == part.npos) return {};
    }
    return result;
}

// Numeric prerelease identifiers compare by value, so rc.10 follows rc.2.
// A final release supersedes every preview with the same numeric version.
bool laterSuffix(std::string_view left, std::string_view right) {
    if (left.empty() || right.empty()) return left.empty() && !right.empty();
    while (!left.empty() && !right.empty()) {
        const auto a = takePart(left, '.');
        const auto b = takePart(right, '.');
        if (a == b) continue;
        const bool aNumeric = a.find_first_not_of("0123456789") == a.npos;
        const bool bNumeric = b.find_first_not_of("0123456789") == b.npos;
        if (aNumeric != bNumeric) return bNumeric;
        if (aNumeric && a.size() != b.size()) return a.size() > b.size();
        return a > b;
    }
    return !left.empty();
}

using Digest = std::array<unsigned char, 32>;

bool hashBytes(std::string_view bytes, Digest& hash) {
    return BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0,
        reinterpret_cast<PUCHAR>(const_cast<char*>(bytes.data())),
        static_cast<ULONG>(bytes.size()), hash.data(), static_cast<ULONG>(hash.size())) >= 0;
}

std::string sha256(std::string_view bytes) {
    Digest hash{};
    if (!hashBytes(bytes, hash)) return {};
    std::string hex;
    for (const auto b : hash) {
        constexpr char digits[] = "0123456789abcdef";
        hex += digits[b >> 4];
        hex += digits[b & 15];
    }
    return hex;
}

// The detached signature covers a canonical, LF-terminated ASCII record.
// Reconstruct it from checked fields rather than accepting a second parser
// or a release-supplied key, file path, URL or update channel.
bool signedByPublisher(const Release& release, size_t length, std::string_view signature) {
    if (signature.size() != 64) return false;
    const std::string record = std::string("Crystune update v1\nMitsukiJoe/Crystune\nwindows-x64\n") +
        (release.preview ? "preview\n" : "stable\n") + release.version + "\n" +
        release.filename() + "\n" + std::to_string(length) + "\n" + release.digest + "\n";
    Digest hash{};
    if (!hashBytes(record, hash)) return false;
    struct {
        BCRYPT_ECCKEY_BLOB header{BCRYPT_ECDSA_PUBLIC_P256_MAGIC, 32};
        unsigned char coordinates[64]{};
    } blob;
    constexpr std::string_view pin = CRYSTUNE_UPDATE_PIN;
    static_assert(pin.size() == 128);
    for (size_t i = 0; i < sizeof(blob.coordinates); ++i) {
        const auto from = pin.data() + 2 * i;
        auto result = std::from_chars(from, from + 2, blob.coordinates[i], 16);
        if (result.ec != std::errc{} || result.ptr != from + 2) return false;
    }
    BCRYPT_KEY_HANDLE key = nullptr;
    if (BCryptImportKeyPair(BCRYPT_ECDSA_P256_ALG_HANDLE, nullptr, BCRYPT_ECCPUBLIC_BLOB,
                            &key, reinterpret_cast<PUCHAR>(&blob), sizeof(blob), 0) < 0) return false;
    const auto status = BCryptVerifySignature(key, nullptr, hash.data(), static_cast<ULONG>(hash.size()),
        reinterpret_cast<PUCHAR>(const_cast<char*>(signature.data())), 64, 0);
    BCryptDestroyKey(key);
    return status == 0;
}

bool readAssets(const JsonObject& item, Release& result) {
    const auto name = result.filename();
    bool haveChecksum = false;
    bool haveSignature = false;
    for (const auto& entry : item.GetNamedArray(L"assets")) {
        auto asset = entry.GetObject();
        const auto file = winrt::to_string(asset.GetNamedString(L"name"));
        if (file != name && file != name + ".sha256" && file != name + ".sig") continue;
        // Never let a release provide an arbitrary download host or path.
        const auto url = result.url() + file.substr(name.size());
        if (asset.GetNamedString(L"state") != L"uploaded" ||
            winrt::to_string(asset.GetNamedString(L"browser_download_url")) != url) return false;
        const double size = asset.GetNamedNumber(L"size");
        if (file == name + ".sig") {
            if (haveSignature || size != 64) return false;
            haveSignature = true;
            continue;
        }
        if (file != name) {
            if (haveChecksum || size < 1 || size > 512) return false;
            haveChecksum = true;
            continue;
        }
        if (result.size || size < 1 || size > kMaxDownload) return false;
        result.size = static_cast<size_t>(size);
        const auto digest = winrt::to_string(asset.GetNamedString(L"digest", L""));
        if (!digest.starts_with("sha256:") || digest.size() != 71 ||
            digest.find_first_not_of("0123456789abcdef", 7) != digest.npos) return false;
        result.digest = digest.substr(7);
    }
    return result.size && haveChecksum && haveSignature;
}
} // namespace

std::string Release::filename() const {
    return "Crystune-" + version + "-windows-x64.zip";
}

std::string Release::path() const {
    return "/MitsukiJoe/Crystune/releases/download/v" + version + "/" + filename();
}

std::string Release::url() const {
    return "https://github.com" + path();
}

bool newer(std::string_view candidate, std::string_view current) {
    const auto a = parseVersion(candidate);
    const auto b = parseVersion(current);
    if (!a || !b) return false;
    if (a->parts != b->parts) return a->parts > b->parts;
    return laterSuffix(a->suffix, b->suffix);
}

std::string stableVersion(std::string_view redirect, std::string_view current) {
    constexpr std::string_view prefix = "https://github.com/MitsukiJoe/Crystune/releases/tag/v";
    if (!redirect.starts_with(prefix)) return {};
    const auto tag = redirect.substr(prefix.size());
    if (tag.find('-') != tag.npos || !newer(tag, current)) return {};
    return std::string(tag);
}

std::string publicDigest(std::string_view assets, std::string_view version) {
    // The GitHub asset list omits precise byte counts. Accept a digest only
    // inside the expected ZIP's own list item, never from release notes.
    const auto path = Release{std::string(version)}.path();
    const auto link = "href=\"" + path + "\"";
    for (const auto suffix : {"", ".sha256", ".sig"}) {
        const auto item = "href=\"" + path + suffix + "\"";
        const auto first = assets.find(item);
        if (first == assets.npos || assets.find(item, first + item.size()) != assets.npos) return {};
    }
    const auto pos = assets.find(link);
    assets.remove_prefix(pos + link.size());
    const auto end = assets.find("</li>");
    if (end == assets.npos) return {};
    const auto row = assets.substr(0, end);
    const auto start = row.find(">sha256:");
    if (start == row.npos || row.find("<li") != row.npos) return {};
    const auto digest = row.substr(start + 8, 64);
    if (digest.size() != 64 || digest.find_first_not_of("0123456789abcdef") != digest.npos ||
        !row.substr(start + 8 + 64).starts_with('<')) return {};
    return std::string(digest);
}

std::optional<Release> findRelease(std::string_view json, std::string_view current, bool previews) {
    std::optional<Release> best;
    for (const auto& entry : JsonArray::Parse(winrt::to_hstring(json))) {
        auto item = entry.GetObject();
        if (item.GetNamedBoolean(L"draft")) continue;
        auto tag = winrt::to_string(item.GetNamedString(L"tag_name"));
        if (!tag.starts_with('v')) continue;
        Release candidate;
        candidate.version = tag.substr(1);
        candidate.preview = item.GetNamedBoolean(L"prerelease") || tag.find('-') != tag.npos;
        if ((!previews && candidate.preview) ||
            !newer(candidate.version, best ? best->version : current)) continue;
        if (readAssets(item, candidate)) best = std::move(candidate);
    }
    return best;
}

bool verifyDownload(const Release& release, std::string_view zip, std::string_view checksum,
                    std::string_view signature) {
    if (!parseVersion(release.version) || (!release.preview && release.version.find('-') != std::string::npos))
        return false;
    if (checksum.ends_with('\n')) checksum.remove_suffix(1);
    if (checksum.ends_with('\r')) checksum.remove_suffix(1);
    return !zip.empty() && (!release.size || zip.size() == release.size) &&
           zip.size() <= kMaxDownload && release.digest.size() == 64 &&
           checksum == release.digest + "  " + release.filename() && sha256(zip) == release.digest &&
           signedByPublisher(release, zip.size(), signature);
}

std::string readExecutable(std::string_view zip, std::string_view version) {
    std::string exe;
    if (!crystune_read_update_exe(zip.data(), zip.size(), version.data(), version.size(), &exe,
        [](void* to, const void* bytes, size_t size) noexcept {
            try {
                static_cast<std::string*>(to)->assign(static_cast<const char*>(bytes), size);
                return true;
            } catch (...) {
                return false;
            }
        })) return {};
    return exe;
}
} // namespace crystune::update
