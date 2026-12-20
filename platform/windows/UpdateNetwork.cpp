#include "UpdateInternal.h"
#include "CrystuneVersion.h"

#include <windows.h>
#include <winhttp.h>
#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Xml.Dom.h>

#include <algorithm>
#include <atomic>
#include <ctime>
#include <memory>
#include <stdexcept>

namespace crystune::update {
namespace {
using Internet = std::unique_ptr<void, decltype(&WinHttpCloseHandle)>;
enum class Resource { Api, Latest, Assets, File };
std::atomic<std::time_t> apiReset{0};

void require(bool ok) {
    if (!ok) throw std::runtime_error("Update request failed");
}

// The worker owns the request handle and is the only thread that closes it.
// The UI only signals an event. WinHTTP can finish a read after cancellation,
// so the callback owns the buffer until the final HANDLE_CLOSING notification.
struct Transfer {
    winrt::handle event{CreateEventW(nullptr, FALSE, FALSE, nullptr)};
    DWORD completion = 0;
    DWORD received = 0;
    char buffer[32768];

    static void CALLBACK notify(HINTERNET, DWORD_PTR context, DWORD status, void*, DWORD length) {
        auto* self = reinterpret_cast<Transfer*>(context);
        if (!self) return;
        if (status == WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING) {
            delete self;
        } else if (status != WINHTTP_CALLBACK_STATUS_HANDLE_CREATED) {
            self->completion = status;
            self->received = length;
            SetEvent(self->event.get());
        }
    }

    static Transfer& attach(HINTERNET request) {
        auto state = std::make_unique<Transfer>();
        DWORD_PTR context = reinterpret_cast<DWORD_PTR>(state.get());
        constexpr DWORD events = WINHTTP_CALLBACK_FLAG_HANDLES | WINHTTP_CALLBACK_FLAG_REQUEST_ERROR |
            WINHTTP_CALLBACK_FLAG_SENDREQUEST_COMPLETE | WINHTTP_CALLBACK_FLAG_HEADERS_AVAILABLE |
            WINHTTP_CALLBACK_FLAG_READ_COMPLETE;
        require(state->event && WinHttpSetStatusCallback(request, notify, events, 0) !=
                                  WINHTTP_INVALID_STATUS_CALLBACK);
        require(WinHttpSetOption(request, WINHTTP_OPTION_CONTEXT_VALUE, &context, sizeof(context)));
        return *state.release();
    }

    void wait(DWORD expected, ULONGLONG deadline, std::stop_token stop) {
        const auto now = GetTickCount64();
        require(!stop.stop_requested() && now < deadline &&
                WaitForSingleObject(event.get(), static_cast<DWORD>(deadline - now)) == WAIT_OBJECT_0 &&
                !stop.stop_requested() && completion == expected);
    }
};

// Both initial destinations are constants. An asset may follow a single HTTPS
// redirect onto GitHub's release CDN. Keep credentials, cookies and automatic
// redirects disabled, including when WinHTTP uses the system proxy.
std::string get(Resource resource, const std::wstring& path, size_t limit, std::stop_token stop) {
    require(!stop.stop_requested());
    const wchar_t* host = resource == Resource::Api ? L"api.github.com" : L"github.com";
    Internet session(WinHttpOpen(L"Crystune/" CRYSTUNE_VERSION_W, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, WINHTTP_FLAG_ASYNC), WinHttpCloseHandle);
    require(session && WinHttpSetTimeouts(session.get(), 5000, 6000, 8000, 12000));
    const auto deadline = GetTickCount64() + 60000;
    std::wstring target = path;
    for (int hop = 0; hop <= 1; ++hop) {
        require(!stop.stop_requested());
        Internet connection(WinHttpConnect(session.get(), host, INTERNET_DEFAULT_HTTPS_PORT, 0),
                            WinHttpCloseHandle);
        require(connection != nullptr);
        Internet request(WinHttpOpenRequest(connection.get(), L"GET", target.c_str(), nullptr,
            WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE | WINHTTP_FLAG_REFRESH),
            WinHttpCloseHandle);
        DWORD disable = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
        require(request && WinHttpSetOption(request.get(), WINHTTP_OPTION_DISABLE_FEATURE,
                                            &disable, sizeof(disable)));
        auto& transfer = Transfer::attach(request.get());
        std::stop_callback cancel(stop, [event = transfer.event.get()] { SetEvent(event); });
        require(!stop.stop_requested() && WinHttpSendRequest(request.get(),
            WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0,
            reinterpret_cast<DWORD_PTR>(&transfer)));
        transfer.wait(WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE, deadline, stop);
        require(WinHttpReceiveResponse(request.get(), nullptr) != 0);
        transfer.wait(WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE, deadline, stop);
        DWORD status = 0;
        DWORD size = sizeof(status);
        require(WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                    nullptr, &status, &size, nullptr) != 0);
        if (resource == Resource::Api && (status == 403 || status == 429)) {
            // Respect GitHub's reset time even on subsequent manual checks.
            DWORD reset = 0, retry = 0, remaining = 1;
            size = sizeof(reset);
            WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_CUSTOM | WINHTTP_QUERY_FLAG_NUMBER,
                                L"X-RateLimit-Reset", &reset, &size, nullptr);
            size = sizeof(remaining);
            WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_CUSTOM | WINHTTP_QUERY_FLAG_NUMBER,
                                L"X-RateLimit-Remaining", &remaining, &size, nullptr);
            size = sizeof(retry);
            WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_RETRY_AFTER | WINHTTP_QUERY_FLAG_NUMBER,
                                nullptr, &retry, &size, nullptr);
            require(status == 429 || !remaining || retry);
            apiReset = std::max(std::time(nullptr) + std::max(60ul, retry),
                                static_cast<std::time_t>(reset));
            return {};
        }
        if (!hop && (status == 301 || status == 302 || status == 307 || status == 308)) {
            wchar_t location[8192]{};
            size = sizeof(location);
            require(WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_LOCATION, nullptr,
                                        location, &size, nullptr) != 0);
            if (resource == Resource::Latest) return winrt::to_string(location);
            require(resource == Resource::File && validAssetRedirect(location));
            host = L"release-assets.githubusercontent.com";
            target = std::wstring_view(location).substr(std::wstring_view(location).find('/', 8));
            continue;
        }
        if (status != 200 || resource == Resource::Latest)
            throw std::runtime_error("Update HTTP " + std::to_string(status));
        std::string bytes;
        do {
            require(!stop.stop_requested() && GetTickCount64() < deadline &&
                    WinHttpReadData(request.get(), transfer.buffer, sizeof(transfer.buffer), nullptr));
            transfer.wait(WINHTTP_CALLBACK_STATUS_READ_COMPLETE, deadline, stop);
            require(transfer.received <= limit - bytes.size());
            bytes.append(transfer.buffer, transfer.received);
        } while (transfer.received);
        return bytes;
    }
    throw std::runtime_error("Update redirect refused");
}
} // namespace

bool validAssetRedirect(std::wstring_view url) {
    return url.starts_with(L"https://release-assets.githubusercontent.com/") &&
           url.find_first_of(L"\r\n\\#") == url.npos;
}

std::optional<Release> checkPublicReleases(std::string_view current, bool previews, std::stop_token stop) {
    // On shared networks the unauthenticated REST quota can already be spent.
    // Only /latest can identify a stable tag. Feed-only tags are manual previews,
    // even if they have no suffix. Never fetch any URL supplied by the feed.
    const auto location = get(Resource::Latest, L"/MitsukiJoe/Crystune/releases/latest", 0, stop);
    constexpr std::string_view releases = "https://github.com/MitsukiJoe/Crystune/releases";
    require(location == releases || location.starts_with(std::string(releases) + "/tag/v"));
    Release candidate{stableVersion(location, current)};
    if (previews) {
        using namespace winrt::Windows::Data::Xml::Dom;
        XmlDocument feed;
        XmlLoadSettings settings;
        settings.ProhibitDtd(true);
        settings.ResolveExternals(false);
        settings.MaxElementDepth(16);
        feed.LoadXml(winrt::to_hstring(get(Resource::Assets,
            L"/MitsukiJoe/Crystune/releases.atom", 1024 * 1024, stop)), settings);
        const auto prefix = std::string(releases) + "/tag/v";
        for (auto const& link : feed.GetElementsByTagName(L"link")) {
            const auto url = winrt::to_string(link.as<XmlElement>().GetAttribute(L"href"));
            if (!url.starts_with(prefix)) continue;
            const auto tag = url.substr(prefix.size());
            if (!newer(tag, candidate.version.empty() ? current : candidate.version)) continue;
            candidate.version = tag;
            candidate.preview = true;
        }
    }
    if (candidate.version.empty()) return {};
    const auto path = L"/MitsukiJoe/Crystune/releases/expanded_assets/v" +
                      std::wstring(winrt::to_hstring(candidate.version));
    candidate.digest = publicDigest(get(Resource::Assets, path, 1024 * 1024, stop), candidate.version);
    if (candidate.digest.empty()) return {}; // Older releases have no detached signature.
    return candidate;
}

std::optional<Release> checkOnline(std::string_view current, bool previews, std::stop_token stop) {
    if (std::time(nullptr) >= apiReset) {
        auto json = get(Resource::Api, L"/repos/MitsukiJoe/Crystune/releases?per_page=20",
                        2 * 1024 * 1024, stop);
        if (!json.empty()) return findRelease(json, current, previews);
    }
    return checkPublicReleases(current, previews, stop);
}

std::string download(const Release& release, std::stop_token stop) {
    const auto path = std::wstring(winrt::to_hstring(release.path()));
    const auto checksum = get(Resource::File, path + L".sha256", 512, stop);
    const auto signature = get(Resource::File, path + L".sig", 64, stop);
    if (signature.size() != 64) return {};
    const auto zip = get(Resource::File, path, release.size ? release.size : kMaxDownload, stop);
    if (stop.stop_requested() || !verifyDownload(release, zip, checksum, signature) ||
        stop.stop_requested()) return {};
    return readExecutable(zip, release.version);
}
} // namespace crystune::update
