#include <windows.h>
#include <atomic>
#include <fstream>
#include <string>
#include <winrt/base.h>

#include "TestChecks.h"
#include "CrystuneVersion.h"
#include "UpdateInternal.h"
#include "Updater.h"

namespace {
using namespace crystune::update;
namespace fs = std::filesystem;

void checkSchedule() {
    const auto day = 24ull * 60 * 60 * 1000;
    auto check = [](bool previews, std::stop_token) -> std::optional<Release> {
        return Release{previews ? "2.0.0-rc.1" : "1.2.0", {}, 1, previews};
    };
    auto fetch = [](const Release&, std::stop_token) -> std::string { return "verified"; };
    Updater updates(check, fetch);
    auto wait = [](Updater& u, Phase expected, uint64_t now) {
        for (int i = 0; i < 300 && u.phase() != expected; ++i) {
            u.tick(now);
            Sleep(5);
        }
        CHECK(u.phase() == expected);
    };
    CHECK(updates.autoCheck && !updates.onExit);
    CHECK(updates.tick(10));
    wait(updates, Phase::Available, 10);
    CHECK(!updates.tick(10 + day - 1));
    CHECK(updates.tick(10 + day));
    wait(updates, Phase::Available, 10 + day);
    updates.setOnExit(true, 11 + day);
    wait(updates, Phase::Ready, 11 + day);
    CHECK(updates.shouldInstall() && !updates.restartRequested());
    updates.setOnExit(false, 12 + day);
    CHECK(!updates.shouldInstall());
    updates.activate(13 + day);
    wait(updates, Phase::Ready, 13 + day);
    CHECK(updates.restartRequested());
    updates.cancelRestart();
    CHECK(!updates.shouldInstall());
    updates.setAutoCheck(false, 14 + day);
    CHECK(!updates.tick(15 + day * 2));
    CHECK(!updates.onExit && !updates.autoCheck);
    Updater manual(check, fetch);
    manual.setAutoCheck(false, 0);
    manual.activate(1);
    wait(manual, Phase::Available, 2);
    CHECK(manual.preview());
    manual.activate(3);
    wait(manual, Phase::Ready, 4);
    CHECK(manual.shouldInstall() && manual.restartRequested());
    manual.cancelRestart();
    manual.setOnExit(true, 5);
    CHECK(manual.autoCheck && !manual.shouldInstall());
    Updater offline([](bool, std::stop_token) -> std::optional<Release> { throw 1; }, fetch);
    CHECK(offline.tick(20));
    wait(offline, Phase::CheckFailed, 21);
    CHECK(!offline.tick(22));
    offline.activate(23);
    CHECK(offline.phase() == Phase::Checking);
    wait(offline, Phase::CheckFailed, 24);

    Updater denied(check, [](const Release&, std::stop_token) -> std::string { return {}; });
    denied.setOnExit(true, 0);
    wait(denied, Phase::Manual, 1);
    CHECK(!denied.shouldInstall() && !denied.restartRequested());

    Updater broken(check, [](const Release&, std::stop_token) -> std::string { throw 1; });
    broken.setOnExit(true, 0);
    wait(broken, Phase::DownloadFailed, 1);
    CHECK(!broken.shouldInstall() && !broken.restartRequested());

    // The worker has started but the user revokes permission to install.
    // No late completion can turn the switch back on or restart the player.
    Updater disabled(check, fetch);
    disabled.setOnExit(true, 0);
    wait(disabled, Phase::Downloading, 1);
    disabled.setAutoCheck(false, 2);
    disabled.tick(day + 1);
    CHECK(disabled.phase() == Phase::Idle);
    CHECK(!disabled.shouldInstall() && !disabled.onExit);

    // A check failure on the next day must not discard a verified update.
    static int checks = 0;
    Updater cached([](bool, std::stop_token) -> std::optional<Release> {
        if (++checks > 1) throw 1;
        return Release{"1.2.0"};
    }, fetch);
    cached.setOnExit(true, 0);
    wait(cached, Phase::Ready, 1);
    CHECK(cached.tick(day));
    wait(cached, Phase::Ready, day + 1);
    CHECK(cached.shouldInstall() && !cached.restartRequested());

    static int calls = 0;
    static int downloads = 0;
    Updater withdrawn([](bool, std::stop_token) -> std::optional<Release> {
        if (++calls == 3) return {};
        return Release{"1.2.0"};
    }, [](const Release&, std::stop_token) -> std::string {
        ++downloads;
        return "valid";
    });
    withdrawn.setOnExit(true, 0);
    wait(withdrawn, Phase::Ready, 1);
    CHECK(withdrawn.tick(day));
    wait(withdrawn, Phase::Ready, day + 1);
    CHECK(downloads == 1 && withdrawn.shouldInstall());
    CHECK(withdrawn.tick(day * 2));
    wait(withdrawn, Phase::Current, day * 2 + 1);
    CHECK(!withdrawn.shouldInstall());
}

void checkCancellation() {
    static std::atomic<int> calls{0};
    static std::atomic<bool> unblock{false};
    static std::atomic<bool> cancelled{false};
    Updater updates([](bool, std::stop_token) -> std::optional<Release> { return Release{"1.2.0"}; },
                    [](const Release&, std::stop_token stop) -> std::string {
        ++calls;
        while (!unblock) Sleep(2);
        cancelled = stop.stop_requested();
        return "late result";
    });
    updates.setOnExit(true, 0);
    for (int i = 0; !calls && i < 500; ++i) {
        updates.tick(1);
        Sleep(3);
    }
    CHECK(calls == 1);
    for (int i = 0; i < 4; ++i) {
        updates.setOnExit(false, 2);
        updates.setOnExit(true, 3);
        updates.tick(4);
        Sleep(10);
    }
    updates.setOnExit(false, 5);
    CHECK(calls == 1 && updates.busy() && updates.cancelling());
    unblock = true;
    for (int i = 0; updates.busy() && i < 300; ++i) {
        updates.tick(6);
        Sleep(5);
    }
    CHECK(cancelled && !updates.busy() && !updates.shouldInstall() && !updates.restartRequested());
    CHECK(updates.phase() == Phase::Available);

    // When the last choice was "on", start exactly one fresh download
    // after cancellation. A cancelled check must never publish its result.
    unblock = false;
    cancelled = false;
    updates.setOnExit(true, 7);
    for (int i = 0; calls < 2 && i < 300; ++i) Sleep(5);
    CHECK(calls == 2);
    updates.setOnExit(false, 8);
    updates.setOnExit(true, 9);
    CHECK(updates.cancelling());
    unblock = true;
    for (int i = 0; updates.busy() && i < 300; ++i) {
        updates.tick(10);
        Sleep(5);
    }
    CHECK(calls == 3 && !updates.busy() && updates.shouldInstall() && !updates.restartRequested());

    static std::atomic<int> checks{0};
    Updater again([](bool, std::stop_token stop) -> std::optional<Release> {
        if (++checks == 1) {
            for (int i = 0; i < 500 && !stop.stop_requested(); ++i) Sleep(3);
            return Release{"9.0.0"};
        }
        return {};
    }, [](const Release&, std::stop_token) -> std::string { return "unexpected"; });
    again.tick(1);
    again.setAutoCheck(false, 2);
    again.setAutoCheck(true, 3);
    for (int i = 0; again.busy() && i < 300; ++i) {
        again.tick(4);
        Sleep(5);
    }
    CHECK(checks == 2 && again.phase() == Phase::Current && !again.shouldInstall());

    std::stop_source stopped;
    stopped.request_stop();
    bool aborted = false;
    try {
        download(Release{"1.2.0"}, stopped.get_token());
    } catch (const std::runtime_error&) { aborted = true; }
    CHECK(aborted);
}

std::string readAll(const fs::path& file) {
    std::ifstream input(file, std::ios::binary);
    CHECK(input.good());
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

void checkReplacement(const fs::path& self) {
    const auto dir = fs::temp_directory_path() /
                     (L"crystune-update-test-音乐 Player " + std::to_wstring(GetCurrentProcessId()) +
                      L"-" + std::to_wstring(GetTickCount64()));
    CHECK(fs::create_directory(dir));
    const auto app = dir / "Crystune.exe";
    const auto backup = dir / "Crystune.exe.previous";
    const auto marker = dir / "started.ok";
    const auto other = dir / "README.md";
    const auto old = readAll(self);
    const auto next = old + "new build";
    fs::copy_file(self, app);
    std::ofstream(other) << "keep";
    std::ofstream(backup) << "user file";
    // A portable folder may contain the user's own backup. The updater
    // must neither reserve its name nor remove it, even for a real image.
    CHECK(canReplace(app));
    confirmStartup(app);
    CHECK(readAll(backup) == "user file");
    fs::remove(backup);
    fs::copy_file(self, backup);
    confirmStartup(app);
    CHECK(readAll(backup) == old);
    CHECK(canReplace(app));
    CHECK(SetFileAttributesW(app.c_str(), FILE_ATTRIBUTE_READONLY));
    CHECK(!canReplace(app));
    CHECK(!install(app, next, CRYSTUNE_VERSION_TEXT, false));
    CHECK(SetFileAttributesW(app.c_str(), FILE_ATTRIBUTE_NORMAL));
    CHECK(!canReplace(other));
    const auto originalIdentity = identify(app);
    CHECK(originalIdentity);
    // A portable player can be replaced manually while a download is in memory.
    // A different file can carry exactly the same PE version as the running app.
    const auto swapped = dir / "other.exe";
    fs::copy_file(app, swapped);
    CHECK(MoveFileExW(swapped.c_str(), app.c_str(), MOVEFILE_REPLACE_EXISTING));
    CHECK(!canReplace(app, originalIdentity));
    CHECK(!install(app, "bad", CRYSTUNE_VERSION_TEXT, false));
    CHECK(!install(app, next, "0.0.0-wrong", false));
    HANDLE locked = CreateFileW(app.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                OPEN_EXISTING, 0, nullptr);
    CHECK(locked != INVALID_HANDLE_VALUE);
    CHECK(!canReplace(app));
    CHECK(!install(app, next, CRYSTUNE_VERSION_TEXT, false));
    CloseHandle(locked);
    CHECK(readAll(app) == old);
    CHECK(install(app, next, CRYSTUNE_VERSION_TEXT, false));
    CHECK(readAll(app) == next && !fs::exists(marker));
    CHECK(!canReplace(app));
    CHECK(readAll(backup) == old);
    const auto receipt = dir / "Crystune.exe.update";
    fs::path owned;
    for (const auto& file : fs::directory_iterator(dir)) {
        if (file.path() != backup && file.path().extension() == L".previous") {
            CHECK(owned.empty());
            owned = file.path();
        }
    }
    CHECK(!owned.empty() && readAll(owned) == old && fs::exists(receipt));
    // Never erase a replacement backup, even if its entire contents match.
    fs::rename(owned, swapped);
    fs::copy_file(swapped, owned);
    confirmStartup(app);
    CHECK(fs::exists(owned) && fs::exists(receipt));
    fs::remove(owned);
    fs::rename(swapped, owned);
    fs::rename(receipt, swapped);
    std::ofstream(receipt) << "unrelated";
    confirmStartup(app);
    CHECK(fs::exists(owned) && readAll(receipt) == "unrelated");
    fs::remove(receipt);
    fs::rename(swapped, receipt);
    confirmStartup(app);
    CHECK(canReplace(app) && !fs::exists(owned) && !fs::exists(receipt));
    const auto failed = install(app, old, CRYSTUNE_VERSION_TEXT, true, {},
        [](const fs::path& target, const std::wstring& id, uint32_t) {
            // Opening a second instance at this path must not confirm a failed
            // launch, even if the receipt and target both match.
            winrt::handle transaction(CreateEventW(nullptr, TRUE, FALSE, id.c_str()));
            winrt::handle unrelated(CreateEventW(nullptr, TRUE, FALSE, (id + L".0").c_str()));
            CHECK(transaction && unrelated);
            confirmStartup(target);
            CHECK(WaitForSingleObject(transaction.get(), 0) == WAIT_TIMEOUT);
            CHECK(WaitForSingleObject(unrelated.get(), 0) == WAIT_TIMEOUT);
            return false;
        });
    CHECK(failed.status == InstallStatus::RolledBack);
    CHECK(readAll(app) == next);
    // Creating a process is not proof that its main window initialized.
    // Launch a real child that exits before reporting readiness.
    const auto fail = dir / "fail-startup";
    std::ofstream(fail) << "fail";
    CHECK(install(app, old, CRYSTUNE_VERSION_TEXT, true).status == InstallStatus::RolledBack);
    CHECK(readAll(app) == next && canReplace(app));
    fs::remove(fail);
    const auto slow = dir / "slow-startup";
    std::ofstream(slow) << "slow";
    const auto timeout = install(app, old, CRYSTUNE_VERSION_TEXT, true, {}, launchAndWait, 100);
    CHECK(timeout.status == InstallStatus::RolledBack);
    CHECK(readAll(app) == next && canReplace(app));
    fs::remove(slow);
    static winrt::file_handle busy;
    const auto blocked = install(app, old, CRYSTUNE_VERSION_TEXT, true, {},
        [](const fs::path& target, const std::wstring&, uint32_t) {
            busy.attach(CreateFileW(target.c_str(), GENERIC_READ, FILE_SHARE_READ,
                                   nullptr, OPEN_EXISTING, 0, nullptr));
            CHECK(busy);
            return false;
        });
    CHECK(blocked.status == InstallStatus::RecoveryNeeded && !blocked.backup.empty());
    busy.close();
    CHECK(readAll(blocked.backup) == next && readAll(app) == old);
    confirmStartup(app);
    CHECK(fs::exists(blocked.backup) && fs::exists(receipt) && !canReplace(app));
    CHECK(MoveFileExW(blocked.backup.c_str(), app.c_str(), MOVEFILE_REPLACE_EXISTING));
    confirmStartup(app);
    CHECK(!fs::exists(receipt) && canReplace(app) && readAll(app) == next);
    CHECK(install(app, old, CRYSTUNE_VERSION_TEXT, true));
    for (int i = 0; i < 100 && !fs::exists(marker); ++i) Sleep(50);
    CHECK(fs::exists(marker) && readAll(app) == old);
    CHECK(readAll(marker) == "1");
    confirmStartup(app);
    CHECK(readAll(other) == "keep" && readAll(backup) == old);
    fs::remove(backup);
    for (int i = 0; i < 100 && !DeleteFileW(app.c_str()); ++i) Sleep(50);
    fs::remove(marker);
    fs::remove(other);
    CHECK(fs::remove(dir));
}

// Windows keeps the mapped program open. Exercise replacement and rollback
// from a copy that is itself the running image, not only from the test driver.
void checkRunningImage(const fs::path& self) {
    const auto dir = fs::temp_directory_path() /
        (L"crystune-update-test-live-" + std::to_wstring(GetCurrentProcessId()) +
         L"-" + std::to_wstring(GetTickCount64()));
    CHECK(fs::create_directory(dir));
    const auto app = dir / "Crystune.exe";
    const auto receipt = dir / "Crystune.exe.update";
    const auto marker = dir / "started.ok";
    fs::copy_file(self, app);
    const auto original = identify(app);
    const auto run = [&](const wchar_t* mode) {
        STARTUPINFOW startup{sizeof(startup)};
        PROCESS_INFORMATION process{};
        auto command = L"\"" + app.native() + L"\" " + mode;
        CHECK(CreateProcessW(app.c_str(), command.data(), nullptr, nullptr, FALSE,
                             CREATE_NO_WINDOW, nullptr, dir.c_str(), &startup, &process));
        CloseHandle(process.hThread);
        winrt::handle child(process.hProcess);
        CHECK(WaitForSingleObject(child.get(), 20000) == WAIT_OBJECT_0);
        DWORD code = 0;
        CHECK(GetExitCodeProcess(child.get(), &code) && code == 0);
    };
    run(L"--self-rollback");
    CHECK(identify(app) == original && !fs::exists(receipt) && !fs::exists(marker));
    run(L"--self-update");
    for (int i = 0; i < 100 && fs::exists(receipt); ++i) Sleep(50);
    CHECK(!fs::exists(receipt) && readAll(marker) == "1");
    CHECK(readAll(app) == readAll(self) + "new build");
    for (int i = 0; i < 100 && !DeleteFileW(app.c_str()); ++i) Sleep(50);
    CHECK(fs::remove(marker) && fs::remove(dir));
}

void checkReleases() {
    CHECK(newer("1.10.0", "1.9.9"));
    CHECK(!newer("1.2.0", "1.2.0"));
    CHECK(!newer("1.2.0-rc.10", "1.2.0"));
    CHECK(newer("1.2.0-rc.10", "1.2.0-rc.2"));
    CHECK(newer("1.2.0", "1.2.0-rc.2"));
    CHECK(!newer("2.0.0/../evil", "1.0.0"));
    CHECK(!newer("1.2.3.4", "1.0.0"));
    CHECK(!newer("65536.0.0", "1.0.0"));
    CHECK(!newer("1.3.0-rc..1", "1.0.0"));
    CHECK(!newer("1.3.0-rc.01", "1.0.0"));
    CHECK(!newer("1.3.0-", "1.0.0"));
    const std::string sha = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
    const std::string name = "Crystune-1.10.0-windows-x64.zip";
    auto release = [&](std::string version, bool preview = false) {
        auto asset = [&](std::string suffix) {
            const auto file = "Crystune-" + version + "-windows-x64.zip" + suffix;
            return "{\"name\":\"" + file + "\",\"size\":" + (suffix == ".sig" ? "64" : "3") +
                ",\"state\":\"uploaded\","
                "\"digest\":\"sha256:" + sha + "\",\"browser_download_url\":"
                "\"https://github.com/MitsukiJoe/Crystune/releases/download/v" + version + "/" + file + "\"}";
        };
        return "{\"tag_name\":\"v" + version + "\",\"draft\":false,\"prerelease\":" +
               (preview ? "true" : "false") + ",\"assets\":[" + asset("") + "," +
               asset(".sha256") + "," + asset(".sig") + "]}";
    };
    auto json = "[" + release("2.0.0", true) + "," + release("1.10.0") + "," + release("1.9.0") + "]";
    auto result = findRelease(json, "1.9.0", false);
    CHECK(result && result->version == "1.10.0" && !result->preview);
    const auto preview = findRelease(json, "1.10.0", true);
    CHECK(preview && preview->preview && preview->version == "2.0.0");
    CHECK(!findRelease(json, "1.10.0", false));
    CHECK(!findRelease("[" + release("1.11.0-rc.1") + "]", "1.9.0", false));
    // Correct checksums alone must never grant permission to install.
    CHECK(!verifyDownload(*result, "abc", sha + "  " + name + "\n", {}));
    CHECK(!verifyDownload(*result, "abc", sha + "  " + name + "\n", std::string(64, 'x')));
    // Public test vector from sign-update.ps1 for the three ASCII bytes
    // "abc". These bytes cannot be extracted as a ZIP or installed.
    const std::string sig(
        "\x5f\xb8\x92\x73\x3a\xe1\xd4\xe6\x12\x52\xe2\xa2\xf3\x17\x98\x98"
        "\x10\x1b\x00\x7e\x35\xb4\xf0\xea\x59\x11\xbe\x65\x3b\x45\x1b\xc3"
        "\x40\xcb\x9e\xf3\x87\x77\xc8\x09\x7b\x0e\x5d\x11\xca\x83\xf5\x54"
        "\x3a\x28\x66\xf9\xd7\x41\x02\x55\x41\xed\xba\xef\x51\x74\x2b\x8c", 64);
    const auto sum = sha + "  " + name + "\n";
    CHECK(verifyDownload(*result, "abc", sum, sig));
    CHECK(verifyDownload(Release{"1.10.0", sha}, "abc", sum, sig)); // HTML has no exact size.
    CHECK(!verifyDownload(Release{"1.10.0", sha, 4}, "abc", sum, sig));
    CHECK(!verifyDownload(Release{"1.10.0", sha, 3, true}, "abc", sum, sig));
    CHECK(!verifyDownload(Release{"1.10.1", sha}, "abc",
                          sha + "  Crystune-1.10.1-windows-x64.zip\n", sig));
    CHECK(!verifyDownload(*result, "abd", sum, sig));
    CHECK(!verifyDownload(*result, "abc", sha + "  other.zip\n", sig));
    CHECK(!verifyDownload(*result, "abc", sum, sig.substr(1)));
    CHECK(!verifyDownload(*result, "abc", sum, sig + "x"));
    auto badSignature = sig;
    badSignature[31] ^= 1;
    CHECK(!verifyDownload(*result, "abc", sum, badSignature));
    // The new bytes, sidecar and GitHub metadata all agree with each other.
    // The signature still binds the original archive and must be rejected.
    const std::string changed = "3608bca1e44ea6c4d268eb6db02260269892c0b42b86bbf1e77a6fa16c3c9282";
    CHECK(!verifyDownload(Release{"1.10.0", changed}, "xyz", changed + "  " + name + "\n", sig));
    auto unsignedRelease = "[" + release("1.10.0") + "]";
    unsignedRelease.replace(unsignedRelease.find(".zip.sig"), 8, ".zip.bak");
    CHECK(!findRelease(unsignedRelease, "1.9.0", true));
    auto wrongLength = "[" + release("1.10.0") + "]";
    wrongLength.replace(wrongLength.find(":64,"), 4, ":65,");
    CHECK(!findRelease(wrongLength, "1.9.0", true));
    auto draft = "[" + release("1.10.0") + "]";
    draft.replace(draft.find("false"), 5, "true");
    CHECK(!findRelease(draft, "1.9.0", true));
    auto wrongHash = "[" + release("1.10.0") + "]";
    wrongHash.replace(wrongHash.find("sha256:"), 7, "sha512:");
    CHECK(!findRelease(wrongHash, "1.9.0", true));
    auto noChecksum = "[" + release("1.10.0") + "]";
    noChecksum.replace(noChecksum.find(".zip.sha256"), 11, ".zip.other");
    CHECK(!findRelease(noChecksum, "1.9.0", true));
    auto bad = "[" + release("1.10.0") + "]";
    bad.replace(bad.find("github.com"), 10, "github.com.example");
    CHECK(!findRelease(bad, "1.9.0", true));
    CHECK(validAssetRedirect(L"https://release-assets.githubusercontent.com/assets/file?sig=1"));
    CHECK(!validAssetRedirect(L"http://release-assets.githubusercontent.com/assets/file"));
    CHECK(!validAssetRedirect(L"https://release-assets.githubusercontent.com@evil.example/file"));
    CHECK(!validAssetRedirect(L"https://release-assets.githubusercontent.com.evil.example/file"));
    CHECK(!validAssetRedirect(L"https://github.com/another/repo"));
    // The official latest-release redirect supplies only a version, never
    // a URL for the player to follow. A bare releases page has no stable tag.
    const std::string base = "https://github.com/MitsukiJoe/Crystune/releases";
    CHECK(stableVersion(base + "/tag/v1.10.0", "1.0.0") == "1.10.0");
    CHECK(stableVersion(base, "1.0.0").empty());
    CHECK(stableVersion(base + "/tag/v1.10.0-rc.1", "1.0.0").empty());
    CHECK(stableVersion(base + "/tag/v1.9.0", "1.10.0").empty());
    const std::string path = "/MitsukiJoe/Crystune/releases/download/v1.10.0/" + name;
    const auto asset = "<li><a href=\"" + path + "\"></a><span>sha256:" + sha + "</span></li>";
    const auto checksum = "<li><a href=\"" + path + ".sha256\"></a></li>";
    const auto sidecar = checksum + "<li><a href=\"" + path + ".sig\"></a></li>";
    CHECK(publicDigest(asset + sidecar, "1.10.0") == sha);
    CHECK(publicDigest(asset + checksum, "1.10.0").empty());
    CHECK(publicDigest(asset, "1.10.0").empty());
    CHECK(publicDigest(asset + sidecar, "1.10.1").empty());
    CHECK(publicDigest("<li><a href=\"" + path + "\"></a></li><li>sha256:" + sha +
                       "</li>" + sidecar, "1.10.0").empty());
    CHECK(!verifyDownload(Release{"1.10.0", sha, 0}, "bad", sha + "  " + name + "\n", {}));
}
}

int main(int argc, char** argv) {
    const auto self = applicationPath();
    if (self.filename() == L"Crystune.exe" &&
        self.parent_path().filename().wstring().starts_with(L"crystune-update-test-")) {
        if (argc == 2 && (std::string_view(argv[1]) == "--self-update" ||
                          std::string_view(argv[1]) == "--self-rollback")) {
            const bool rollback = std::string_view(argv[1]) == "--self-rollback";
            const auto fail = self.parent_path() / "fail-startup";
            if (rollback) std::ofstream(fail) << "fail";
            auto status = install(self, readAll(self) + "new build", CRYSTUNE_VERSION_TEXT,
                                  true, identify(self)).status;
            if (rollback) CHECK(fs::remove(fail));
            CHECK(status == (rollback ? InstallStatus::RolledBack : InstallStatus::Installed));
            return 0;
        }
        if (fs::exists(self.parent_path() / "fail-startup")) return 19;
        if (fs::exists(self.parent_path() / "slow-startup")) {
            Sleep(250);
            return 20;
        }
        // The real player treats extra arguments as files to add to the queue.
        std::ofstream(self.parent_path() / "started.tmp") << argc;
        fs::rename(self.parent_path() / "started.tmp", self.parent_path() / "started.ok");
        confirmStartup(self);
        return 0;
    }
    winrt::init_apartment();
    if (argc == 2 && std::string_view(argv[1]) == "--cancel-online") {
        // Make a real asynchronous WinHTTP request, then withdraw consent
        // before allowing a result to be consumed. Never install an update.
        Updater probe;
        CHECK(probe.tick(0) && probe.busy());
        Sleep(30);
        const auto before = GetTickCount64();
        probe.setAutoCheck(false, before);
        CHECK(probe.cancelling());
        while (probe.busy() && GetTickCount64() - before < 3000) {
            probe.tick(GetTickCount64());
            Sleep(5);
        }
        CHECK(!probe.busy() && probe.phase() == Phase::Idle && !probe.shouldInstall());
        std::cout << "Cancelled online check in " << GetTickCount64() - before << " ms\n";
        return 0;
    }
    if (argc == 5 && std::string_view(argv[1]) == "--verify-package") {
        // Verify the actual release ZIP without launching the extracted program.
        const std::string channel = argv[3];
        CHECK(channel == "stable" || channel == "preview");
        Release candidate{argv[2], {}, 0, channel == "preview"};
        const fs::path zip = fs::path(argv[4]) / candidate.filename();
        const auto checksum = readAll(zip.native() + L".sha256");
        candidate.digest = checksum.substr(0, 64);
        const auto signature = readAll(zip.native() + L".sig");
        const auto bytes = readAll(zip);
        CHECK(verifyDownload(candidate, bytes, checksum, signature));
        CHECK(!readExecutable(bytes, candidate.version).empty());
        std::cout << "Verified signed " << channel << " archive and executable\n";
        return 0;
    }
    checkReleases();
    checkSchedule();
    checkCancellation();
    checkReplacement(self);
    checkRunningImage(self);
    // A live probe is opt-in. CTest always runs entirely offline.
    if (argc == 2 && (std::string_view(argv[1]) == "--online" ||
                      std::string_view(argv[1]) == "--public-feed")) {
        try {
            auto release = std::string_view(argv[1]) == "--public-feed"
                ? checkPublicReleases("0.0.0", true) : checkOnline("0.0.0", true);
            if (!release) {
                std::cout << "No eligible signed release. No package accepted.\n";
                return 0;
            }
            CHECK(!download(*release).empty());
            std::cout << "Verified GitHub " << (release->preview ? "preview " : "release ")
                      << release->version << (release->size ? " (API)" : " (public feed)") << '\n';
        } catch (const winrt::hresult_error& e) {
            std::cerr << winrt::to_string(e.message()) << '\n';
            return 1;
        } catch (const std::exception& e) {
            std::cerr << e.what() << '\n';
            return 1;
        }
    }
    // Check what Windows actually reports for the built PE, including suffixes.
    wchar_t path[32768]{};
    CHECK(GetModuleFileNameW(nullptr, path, ARRAYSIZE(path)));
    DWORD ignored = 0;
    std::string info(GetFileVersionInfoSizeW(path, &ignored), '\0');
    CHECK(GetFileVersionInfoW(path, 0, static_cast<DWORD>(info.size()), info.data()));
    void* version = nullptr;
    UINT length = 0;
    CHECK(VerQueryValueW(info.data(), L"\\StringFileInfo\\040904b0\\ProductVersion", &version, &length));
    CHECK(std::wstring(static_cast<wchar_t*>(version)) == CRYSTUNE_VERSION_W);
}
