#define wWinMain crystune_ui_entry_for_playlist_test
#include "main.cpp"
#undef wWinMain

#include "TestChecks.h"
#include <chrono>
#include <iostream>

namespace {

std::filesystem::path makeTempRoot() {
    const auto root = std::filesystem::temp_directory_path() /
                      (L"crystune-playlist-test-" + std::to_wstring(GetTickCount64()));
    std::filesystem::create_directories(root);
    return root;
}

void writeTextFile(const std::filesystem::path& path, const std::string& text) {
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    CHECK(static_cast<bool>(output));
    output << text;
}

void drainPlaylistLoads(App& app) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (app.playlistLoading && std::chrono::steady_clock::now() < deadline) {
        consumePlaylistLoad(app);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(!app.playlistLoading);
}

void testConsecutiveAppends(const std::filesystem::path& root) {
    App app;
    // Use only a message-only window. This test must not touch a user's recent list.
    app.hwnd = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE,
                               nullptr, GetModuleHandleW(nullptr), nullptr);
    CHECK(app.hwnd != nullptr);
    app.miniMode = true;
    app.recentPlaylistIo.close();
    const auto a = (root / L"a.wav").wstring();
    const auto b = (root / L"b.wav").wstring();
    const auto c = (root / L"c.wav").wstring();
    replacePlaylist(app, std::vector<std::wstring>{a}, false);
    queuePlaylistInputs(app, {b}, false, false);
    queuePlaylistInputs(app, {c}, false, false);
    drainPlaylistLoads(app);
    CHECK(playlistPaths(app.playlist) == std::vector<std::wstring>({a, b, c}));

    queuePlaylistInputs(app, {a}, false, false);
    queuePlaylistInputs(app, {b}, false, false);
    queuePlaylistInputs(app, {c}, true, false);
    queuePlaylistInputs(app, {a}, false, false);
    drainPlaylistLoads(app);
    CHECK(playlistPaths(app.playlist) == std::vector<std::wstring>({c, a}));
    CHECK(app.player.state() == WasapiPlayer::State::Stopped);
    // An empty batch and a completed-but-unconsumed load cannot drop later appends.
    queuePlaylistInputs(app, {(root / L"absent.m3u").wstring()}, true, false);
    queuePlaylistInputs(app, {b}, false, false);
    drainPlaylistLoads(app);
    CHECK(playlistPaths(app.playlist) == std::vector<std::wstring>({c, a, b}));
    DestroyWindow(app.hwnd);
    app.hwnd = nullptr;
}

void testQueueSnapshots(const std::filesystem::path& root) {
    const auto path = root / L"session.m3u8";
    const auto track = (root / L"track.flac").wstring();
    std::vector<PlaylistItem> items(kMaxExpandedPlaylistItems + 1, PlaylistItem{track});
    items.back().title = L"Last";
    items.back().cue = true;
    // Existing snapshots have no count record. Still recover every row.
    CHECK(writePlaylistFile(path, items));
    CHECK(readPlaylistFile(path).size() == kMaxExpandedPlaylistItems);
    App restored;
    restored.savedQueuePath = path;
    restored.rememberedPlaylistIndex = items.size() - 1;
    restoreLastPlaylist(restored, false);
    drainPlaylistLoads(restored);
    CHECK(restored.playlist.size() == items.size());
    CHECK(restored.order.current() == items.size() - 1);
    CHECK(currentItem(restored).title == L"Last" && currentItem(restored).cue);
    CHECK(!restored.playlistDirty);
    CHECK(!restored.playlistSave.valid());

    for (auto& item : items) item.artist.assign(180, L'S');
    CHECK(writePlaylistFile(path, items, PlaylistSource::SavedQueue));
    CHECK(std::filesystem::file_size(path) > kMaxPlaylistFileBytes);
    CHECK(readPlaylistFile(path).empty());
    auto all = readPlaylistFile(path, PlaylistSource::SavedQueue);
    CHECK(all.size() == items.size() && all.back().title == L"Last");
    // Reject a truncated snapshot and keep the last complete in-memory queue.
    writeTextFile(path, "#EXTM3U\n#CRYSTUNE-COUNT 2\ntrack.flac\n");
    restoreLastPlaylist(restored, false);
    drainPlaylistLoads(restored);
    CHECK(restored.playlist.size() == items.size());
    CHECK(!restored.playlistDirty);
    CHECK(restored.queueRestoreFailed);
    CHECK(readPlaylistFile(path, PlaylistSource::SavedQueue).empty());
    // Even with the expected row count, the final path can be cut in half.
    writeTextFile(path, "#EXTM3U\n#CRYSTUNE-COUNT 1\ntrack.fl");
    CHECK(readPlaylistFile(path, PlaylistSource::SavedQueue).empty());
    writeTextFile(path, "#EXTM3U\ntrack.flac");
    CHECK(readPlaylistFile(path, PlaylistSource::SavedQueue).size() == 1);
    restoreLastPlaylist(restored, false);
    drainPlaylistLoads(restored);
    CHECK(!restored.queueRestoreFailed && restored.playlist.size() == 1);
    const auto missing = root / L"first-run.m3u8";
    auto first = tryReadPlaylistFile(missing, PlaylistSource::SavedQueue);
    CHECK(first && first->empty());
    CHECK(writePlaylistFile(missing, {}, PlaylistSource::SavedQueue));
    auto cleared = tryReadPlaylistFile(missing, PlaylistSource::SavedQueue);
    CHECK(cleared && cleared->empty());
}

void testAppendAfterRestoreFailure(const std::filesystem::path& root) {
    App app;
    app.hwnd = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE,
                               nullptr, GetModuleHandleW(nullptr), nullptr);
    CHECK(app.hwnd);
    app.recentPlaylistIo.close();
    app.miniMode = true;
    app.savedQueuePath = root / L"damaged.m3u8";
    const auto b = (root / L"opened.wav").wstring();
    const auto c = (root / L"forwarded.wav").wstring();
    app.playlistReplaceMode = false;
    const std::string truncated = "#EXTM3U\n#CRYSTUNE-COUNT 2\ntrack.flac\n";
    writeTextFile(app.savedQueuePath, truncated);
    loadStartupPlaylist(app, {b});
    queuePlaylistInputs(app, {c}, false, true);
    drainPlaylistLoads(app);
    CHECK(playlistPaths(app.playlist) == std::vector<std::wstring>({b, c}));
    flushPlaylistIfDirty(app, true);
    CHECK(app.playlistDirty && app.queueRestoreFailed);
    app.language = UiLanguage::English;
    CHECK(stateText(app) == L"Queue restore failed. Autosave paused");
    {
        std::ifstream previous(app.savedQueuePath, std::ios::binary);
        const std::string bytes(std::istreambuf_iterator<char>{previous}, {});
        CHECK(bytes == truncated);
    }
    app.player.stop();
    // Explicit replacement authorizes saving the new queue.
    queuePlaylistInputs(app, {c}, true, false);
    drainPlaylistLoads(app);
    flushPlaylistIfDirty(app, true);
    CHECK(!app.playlistDirty);
    CHECK(readPlaylistFile(app.savedQueuePath, PlaylistSource::SavedQueue).at(0).path == c);
    DestroyWindow(app.hwnd);
    app.hwnd = nullptr;
}

void testStartupAppendAndExport(const std::filesystem::path& root) {
    App app;
    app.hwnd = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE,
                               nullptr, GetModuleHandleW(nullptr), nullptr);
    CHECK(app.hwnd);
    app.recentPlaylistIo.close();
    app.miniMode = true;
    app.playlistReplaceMode = false;
    app.savedQueuePath = root / L"startup.m3u8";
    const auto a = (root / L"existing.wav").wstring();
    const auto b = (root / L"opened.wav").wstring();
    const auto c = (root / L"forwarded.wav").wstring();
    CHECK(writePlaylistFile(app.savedQueuePath, {PlaylistItem{a}}, PlaylistSource::SavedQueue));
    loadStartupPlaylist(app, {b});
    queuePlaylistInputs(app, {c}, false, true);
    drainPlaylistLoads(app);
    CHECK(playlistPaths(app.playlist) == std::vector<std::wstring>({a, b, c}));
    CHECK(currentItem(app).path == b && app.openPlaybackPath == b);
    app.player.stop();

    const auto exported = root / L"export.m3u8";
    CHECK(startPlaylistExport(app, exported));
    CHECK(!startPlaylistExport(app, exported));
    app.playlistReplaceMode = true;
    loadStartupPlaylist(app, {c});
    drainPlaylistLoads(app);
    CHECK(playlistPaths(app.playlist) == std::vector<std::wstring>({c}));
    CHECK(app.playlistExport.get());
    CHECK(playlistPaths(readPlaylistFile(exported)) == std::vector<std::wstring>({a, b, c}));
    CHECK(startPlaylistExport(app, root / L"missing" / L"cannot-save.m3u8"));
    CHECK(!app.playlistExport.get());
    app.player.stop();
    DestroyWindow(app.hwnd);
    app.hwnd = nullptr;
}

void testRestoreDoesNotReplaceNewerEdits(const std::filesystem::path& root) {
    App app;
    app.savedQueuePath = root / L"reload.m3u8";
    const auto a = (root / L"old.wav").wstring();
    const auto b = (root / L"new.wav").wstring();
    CHECK(writePlaylistFile(app.savedQueuePath, {PlaylistItem{a}}, PlaylistSource::SavedQueue));
    // A Ctrl+L reload may race both the idle save and a new edit made while
    // reading. Exercise both orderings without sleeping on a timing window.
    restoreLastPlaylist(app, true);
    replacePlaylist(app, std::vector<std::wstring>{b}, false);
    drainPlaylistLoads(app);
    CHECK(playlistPaths(app.playlist) == std::vector<std::wstring>({b}));
    restoreLastPlaylist(app, true);
    drainPlaylistLoads(app);
    CHECK(playlistPaths(app.playlist) == std::vector<std::wstring>({b}));
    CHECK(app.playlistDirty && app.player.state() == WasapiPlayer::State::Stopped);
    CHECK(readPlaylistFile(app.savedQueuePath, PlaylistSource::SavedQueue).at(0).path == a);
    app.settingsDirty = false;
    flushPlaylistIfDirty(app, true);
    CHECK(!app.playlistDirty && app.settingsDirty);
    CHECK(readPlaylistFile(app.savedQueuePath, PlaylistSource::SavedQueue).at(0).path == b);
}

void testSaveFailureAndRetry(const std::filesystem::path& root) {
    App app;
    app.savedQueuePath = root / L"locked.m3u8";
    const auto a = (root / L"a.wav").wstring();
    const auto b = (root / L"b.wav").wstring();
    CHECK(writePlaylistFile(app.savedQueuePath, {PlaylistItem{a}}));
    // Deny delete sharing so replacement fails after the sibling has been written.
    const HANDLE held = CreateFileW(app.savedQueuePath.c_str(), GENERIC_READ, FILE_SHARE_READ,
                                    nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    CHECK(held != INVALID_HANDLE_VALUE);
    replacePlaylist(app, std::vector<std::wstring>{b}, false);
    app.nextPlaylistSaveTick = 0;
    flushPlaylistIfDirty(app);
    CHECK(app.playlistSave.valid());
    app.playlistSave.wait();
    flushPlaylistIfDirty(app);
    CHECK(app.playlistDirty && app.playlistSaveFailed && !app.playlistSave.valid());
    CHECK(app.nextPlaylistSaveTick > GetTickCount64());
    CloseHandle(held);
    CHECK(readPlaylistFile(app.savedQueuePath).at(0).path == a);
    for (const auto& file : std::filesystem::directory_iterator(root)) {
        CHECK(file.path().extension() != L".tmp");
    }

    app.nextPlaylistSaveTick = 0;
    flushPlaylistIfDirty(app);
    CHECK(app.playlistSave.valid());
    appendPlaylist(app, std::vector<std::wstring>{a});
    app.playlistSave.wait();
    flushPlaylistIfDirty(app);
    CHECK(app.playlistDirty);
    flushPlaylistIfDirty(app, true);
    CHECK(!app.playlistDirty && !app.playlistSaveFailed && !app.playlistSave.valid());
    const auto saved = readPlaylistFile(app.savedQueuePath, PlaylistSource::SavedQueue);
    CHECK(playlistPaths(saved) == std::vector<std::wstring>({b, a}));
}

void testFailedTracksStopAfterOnePass(const std::filesystem::path& root) {
    for (const size_t size : {1u, 3u}) {
        App app;
        app.language = UiLanguage::English;
        app.repeat = RepeatMode::All;
        app.order.setShuffled(size > 1);
        std::vector<std::wstring> paths;
        for (size_t i = 0; i < size; ++i) {
            paths.push_back((root / (L"missing-" + std::to_wstring(i) + L".wav")).wstring());
        }
        replacePlaylist(app, paths, false);
        app.order.select(size - 1);
        playCurrent(app);
        std::vector<bool> visited(size);
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        for (size_t i = 0; i < size; ++i) {
            while (app.player.state() != WasapiPlayer::State::Error &&
                   std::chrono::steady_clock::now() < deadline) {
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
            CHECK(app.player.state() == WasapiPlayer::State::Error && app.player.sourceFailed());
            CHECK(!visited[app.order.current()]);
            visited[app.order.current()] = true;
            handleSourceFailure(app);
        }
        const auto revision = app.player.metadataRevision();
        for (unsigned tick = 0; tick < 100; ++tick) handleSourceFailure(app);
        CHECK(app.player.metadataRevision() == revision);
        CHECK(app.handledOpenError && app.failedTracks == size);
        CHECK(stateText(app) == L"No playable tracks in the queue");
        CHECK(!app.player.seek(400) && !app.player.seekPending());
        app.repeat = RepeatMode::One;
        playCurrent(app);
        CHECK(app.failedTracks == 0);
        CHECK(app.player.metadataRevision() != revision);
        app.player.stop();
    }
}

}  // namespace

int main() {
    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    CHECK(SUCCEEDED(comHr) || comHr == RPC_E_CHANGED_MODE);

    const auto root = makeTempRoot();
    testConsecutiveAppends(root);
    testQueueSnapshots(root);
    testAppendAfterRestoreFailure(root);
    testStartupAppendAndExport(root);
    testRestoreDoesNotReplaceNewerEdits(root);
    testSaveFailureAndRetry(root);
    testFailedTracksStopAfterOnePass(root);
    const auto playlist = root / L"broken.m3u";
    writeTextFile(playlist,
                  "#EXTM3U\n"
                  "C:\\\\Missing\\\\Local\\\\Track.mp3\n"
                  "\\\\unreachable-host\\share\\album\\01.flac\n"
                  "\\\\?\\UNC\\unreachable-host\\share\\02.wav\n"
                  "relative-missing.ogg\n");

    auto items = readPlaylistFile(playlist);
    CHECK(items.size() == 4);
    CHECK(items[0].path.find(L"Missing") != std::wstring::npos);
    CHECK(items[1].path.rfind(L"\\\\", 0) == 0);
    CHECK(items[3].path.find(L"relative-missing.ogg") != std::wstring::npos);

    const auto bomPlaylist = root / L"utf8-bom.m3u";
    const auto bomTrackDir = root / L"tracks";
    std::filesystem::create_directories(bomTrackDir);
    const auto bomTrack = bomTrackDir / L"menu_mus01.ogg";
    writeTextFile(bomTrack, "OggS");
    {
        std::ofstream output(bomPlaylist, std::ios::binary | std::ios::trunc);
        CHECK(static_cast<bool>(output));
        output << "\xEF\xBB\xBF";
        output << "tracks/menu_mus01.ogg\n";
        output << "tracks/missing_second.ogg\n";
    }
    auto bomItems = readPlaylistFile(bomPlaylist);
    CHECK(bomItems.size() == 2);
    CHECK(bomItems[0].path.find(L'\uFEFF') == std::wstring::npos);
    CHECK(std::filesystem::equivalent(bomItems[0].path, bomTrack));
    CHECK(bomItems[1].path.find(L"missing_second.ogg") != std::wstring::npos);

    const auto started = std::chrono::steady_clock::now();
    filterPlayableItems(items);
    const auto elapsed = std::chrono::steady_clock::now() - started;
    CHECK(items.size() == 4);
    CHECK(elapsed < std::chrono::milliseconds(200));

    App app;
    app.language = UiLanguage::English;
    auto expanded = expandInputFiles(app, {playlist.wstring()});
    CHECK(expanded.size() == 4);

    const auto nested = root / L"nested.m3u8";
    writeTextFile(nested, utf8(playlist.wstring()) + "\n");
    auto nestedItems = expandInputFiles(app, {nested.wstring()});
    CHECK(nestedItems.size() == 4);

    const auto album = root / L"album";
    std::filesystem::create_directories(album);
    const auto wav = album / L"disc.wav";
    writeTextFile(wav, "RIFF");
    const auto cue = album / L"disc.cue";
    writeTextFile(cue,
                  "FILE \"disc.wav\" WAVE\n"
                  "  TRACK 01 AUDIO\n"
                  "    TITLE \"One\"\n"
                  "    INDEX 01 00:00:00\n"
                  "  TRACK 02 AUDIO\n"
                  "    TITLE \"Two\"\n"
                  "    INDEX 01 01:00:00\n");
    const auto outer = root / L"outer.m3u";
    writeTextFile(outer, "album/disc.cue\ntracks/menu_mus01.ogg\n");
    app.cueAsPlaylist = false;
    auto outerItems = expandInputFiles(app, {outer.wstring()});
    CHECK(outerItems.size() == 2);
    CHECK(!outerItems[0].cue);
    CHECK(outerItems[0].externalChapters.size() == 2);
    CHECK(outerItems[0].externalChapters[0].title == L"One");
    CHECK(std::filesystem::equivalent(outerItems[1].path, bomTrack));

    app.cueAsPlaylist = true;
    outerItems = expandInputFiles(app, {outer.wstring()});
    CHECK(outerItems.size() == 3);
    CHECK(outerItems[0].cue);
    CHECK(outerItems[0].title == L"One");
    CHECK(outerItems[1].title == L"Two");
    CHECK(std::filesystem::equivalent(outerItems[2].path, bomTrack));
    app.cueAsPlaylist = false;

    writeTextFile(album / L"Cover.PNG", "png");
    writeTextFile(album / L"image0001.jpg", "jpg");
    auto folderCover = findFolderCover(wav);
    CHECK(folderCover.has_value());
    CHECK(lower(folderCover->path.filename().wstring()) == L"cover.png");
    CHECK(!folderCover->rightAlign);
    std::filesystem::remove(album / L"Cover.PNG");
    folderCover = findFolderCover(wav);
    CHECK(folderCover.has_value());
    CHECK(lower(folderCover->path.filename().wstring()) == L"image0001.jpg");
    CHECK(folderCover->rightAlign);

    const auto deepOuter = root / L"deep-outer.m3u";
    const auto deepMid = root / L"deep-mid.m3u";
    writeTextFile(deepMid, "album/disc.cue\n");
    writeTextFile(deepOuter, utf8(deepMid.wstring()) + "\n");
    auto deepItems = expandInputFiles(app, {deepOuter.wstring()});
    CHECK(deepItems.size() == 1);
    CHECK(upper(std::filesystem::path(deepItems[0].path).extension().wstring()) == L".CUE");

    const auto link = root / L"playlist.m3u.lnk";
    {
        ComPtr<IShellLinkW> shellLink;
        CHECK(SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                          IID_PPV_ARGS(&shellLink))));
        CHECK(SUCCEEDED(shellLink->SetPath(playlist.c_str())));
        ComPtr<IPersistFile> persist;
        CHECK(SUCCEEDED(shellLink.As(&persist)));
        CHECK(SUCCEEDED(persist->Save(link.c_str(), TRUE)));
    }

    const std::wstring resolved = resolveInputPath(link.wstring());
    CHECK(std::filesystem::equivalent(resolved, playlist));

    auto fromLink = expandInputFiles(app, {link.wstring()});
    CHECK(fromLink.size() == 4);

    const auto unsafePlaylist = root / L"unsafe.m3u";
    writeTextFile(unsafePlaylist,
                  "#EXTM3U\n"
                  "http://example.com/1.mp3\n"
                  "https://example.com/2.flac\n"
                  "file:///C:/temp/3.wav\n"
                  "ms-msdt:/id\n"
                  "shell:AppsFolder\n"
                  "::{20D04FE0-3AEA-1069-A2D8-08002B30309D}\n"
                  "tracks/menu_mus01.ogg\n");
    auto safeItems = readPlaylistFile(unsafePlaylist);
    CHECK(safeItems.size() == 1);
    CHECK(std::filesystem::equivalent(safeItems[0].path, bomTrack));

    auto safeExpanded = expandInputFiles(app, {
                                                  L"http://example.com/1.mp3",
                                                  L"file:///C:/temp/3.wav",
                                                  L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}",
                                                  unsafePlaylist.wstring(),
                                              });
    CHECK(safeExpanded.size() == 1);
    CHECK(std::filesystem::equivalent(safeExpanded[0].path, bomTrack));

    {
        std::wstring packed;
        packed.append(L"http://example.com/blocked.mp3");
        packed.push_back(L'\0');
        packed.append(bomTrack.wstring());
        packed.push_back(L'\0');
        packed.push_back(L'\0');
        COPYDATASTRUCT okCds{};
        okCds.dwData = kCopyDataOpenFiles;
        okCds.cbData = static_cast<DWORD>(packed.size() * sizeof(wchar_t));
        okCds.lpData = packed.data();
        const auto unpacked = unpackCopyDataPaths(okCds);
        CHECK(unpacked.size() == 1);
        CHECK(unpacked[0] == bomTrack.wstring());

        std::vector<wchar_t> hugeBuf(kMaxCopyDataBytes / sizeof(wchar_t) + 8, L'A');
        hugeBuf.back() = L'\0';
        COPYDATASTRUCT hugeCds{};
        hugeCds.dwData = kCopyDataOpenFiles;
        hugeCds.cbData = static_cast<DWORD>(hugeBuf.size() * sizeof(wchar_t));
        hugeCds.lpData = hugeBuf.data();
        CHECK(unpackCopyDataPaths(hugeCds).empty());
    }

    std::filesystem::remove_all(root);
    if (SUCCEEDED(comHr)) CoUninitialize();
    std::cout << "playlist_load_test ok\n";
    return 0;
}
