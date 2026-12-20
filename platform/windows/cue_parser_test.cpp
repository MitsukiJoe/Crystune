#define wWinMain crystune_ui_entry_for_cue_test
#include "main.cpp"
#undef wWinMain

#include "TestChecks.h"
#include "AudioTestSupport.h"
#include <iostream>

namespace {

void testSharedArtwork() {
    App app;
    app.metadata.artwork = std::make_shared<const std::vector<uint8_t>>(8 * 1024 * 1024, 1);
    auto snapshot = app.metadata;
    CHECK(snapshot.artwork->data() == app.metadata.artwork->data());
    app.coverTarget = CoverTarget{L"disc.wav", snapshot.artwork, 320};
    CHECK(sameCover(app, L"disc.wav", 320));
    CHECK(!sameCover(app, L"other.wav", 320));
    CHECK(!sameCover(app, L"disc.wav", 640));
    app.metadata.artwork.reset();
    CHECK(!sameCover(app, L"disc.wav", 320));
    CHECK(snapshot.artwork->at(0) == 1);
}

int testCuePlayback() {
    if (audio_test::noOutputDevice()) return 77;
    CHECK(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
    {
        // An empty but well-formed audio stream must not count as a normal
        // track completion, which would restart repeat-all without a limit.
        const auto empty = audio_test::makeSilentWav(0);
        App app;
        app.repeat = RepeatMode::All;
        replacePlaylist(app, std::vector<std::wstring>{empty.wstring()});
        using State = WasapiPlayer::State;
        for (int tick = 0; tick < 500; ++tick) {
            if (app.player.state() == State::Error || app.player.state() == State::Ended) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        CHECK(app.player.state() == State::Error && app.player.sourceFailed());
        handleSourceFailure(app);
        CHECK(app.handledOpenError && app.failedTracks == 1);
        app.player.stop();
        std::filesystem::remove(empty);
    }
    const auto wav = audio_test::makeSilentWav(5);
    {
        // Only the final click is opened. Keep a matching preparation
        // through the posted flush, and retire it on a different click.
        App app;
        app.hwnd = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 320, 320,
                                   nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        CHECK(app.hwnd);
        app.player.setVolume(0);
        app.playlist = {{L"unopened.wav"}, {wav.wstring()}};
        app.order.reset(2);
        app.prepared = std::make_unique<PrefetchResult>();
        app.prepared->path = wav.wstring();
        CHECK(WasapiPlayer::prepareWarmOpen(utf8(wav.wstring()), 0, 500, app.prepared->warm));
        app.prepared->warm.metadata.title = "Preloaded click";
        playQueueIndex(app, 1);
        CHECK(app.playFlushPosted && app.prepared && app.prepared->warm.usable());
        CHECK(app.player.state() == WasapiPlayer::State::Stopped);
        flushPendingPlay(app);
        for (int i = 0; i < 500 && app.player.state() == WasapiPlayer::State::Starting; ++i) Sleep(5);
        CHECK(app.player.metadata().title == "Preloaded click");
        CHECK(!app.prepared && !app.playFlushPosted);
        stopPlayback(app);
        app.prepared = std::make_unique<PrefetchResult>();
        app.prepared->path = wav.wstring();
        playQueueIndex(app, 1);
        playQueueIndex(app, 0);
        CHECK(app.playFlushPosted && !app.prepared);
        DestroyWindow(app.hwnd);
        app.hwnd = nullptr;
    }
    {
        // Exercise the actual prefetch producer and playlist consumer. Once
        // armed, the next song must play even if the UI stops pumping timers.
        const auto first = audio_test::makeSilentWav(1);
        App app;
        app.player.setVolume(0);
        app.playlist = {{first.wstring()}, {wav.wstring()}};
        app.order.reset(2);
        beginColdOrWarmPlay(app, currentItem(app));
        // Keep a matching cover request pending until *after* transition.
        const auto pending = app.nextCover;
        const auto art = pending->begin({wav.wstring(), {}, coverDecodeMaxPx(app)});
        CHECK(art);
        const auto limit = GetTickCount64() + 4000;
        while (GetTickCount64() < limit && app.player.positionMs() < 700 &&
               app.player.state() != WasapiPlayer::State::Error) {
            tickPrefetch(app);
            Sleep(10);
        }
        while (GetTickCount64() < limit && !app.player.transitionId() &&
               app.player.state() == WasapiPlayer::State::Playing) Sleep(5);
        CHECK(app.player.transitionId() && app.player.durationMs() == 5000);
        CHECK(app.order.current() == 0);
        refreshMetadata(app);
        CHECK(app.order.current() == 1 && app.openPlaybackPath == wav.wstring());
        CHECK(app.selectedQueueIndex == 1 && !app.handledEnd);
        CHECK(pending == app.coverLoads && pending->publish(art->generation, {}));
        CHECK(app.coverTarget && pending->matches(*app.coverTarget));
        refreshMetadata(app);
        CHECK(app.order.current() == 1);
        stopPlayback(app);
        std::filesystem::remove(first);
    }
    {
        App app;
        app.hwnd = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 320, 320,
                                   nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        CHECK(app.hwnd);
        CHECK(app.device.ensureMain(app.hwnd, 320, 320));
        SetWindowLongPtrW(app.hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&app));
        app.playlist = {{wav.wstring(), L"Intro", L"Album", 0, 2000, true},
                        {wav.wstring(), L"Song", L"Guest", 2000, 4500, true}};
        app.order.reset(app.playlist.size());
        app.prefetchNextTrack = false;
        // Simulate a preloaded album with an already decoded cover, then let
        // the real WASAPI worker publish its final metadata revision.
        PrefetchResult warm;
        warm.path = wav.wstring();
        CHECK(WasapiPlayer::prepareWarmOpen(utf8(warm.path), 0, 200, warm.warm));
        warm.warm.metadata.artwork = std::make_shared<const std::vector<uint8_t>>(512, 1);
        const auto art = app.nextCover->begin({warm.path, warm.warm.metadata.artwork,
                                               coverDecodeMaxPx(app)});
        CoverLoadResult ready;
        ready.buffers.coverW = ready.buffers.coverH = 1;
        ready.buffers.coverPixels.assign(4, 255);
        CHECK(art && app.nextCover->publish(art->generation, std::move(ready)));
        const auto token = app.prefetch->begin(PrefetchTarget{});
        CHECK(token && app.prefetch->publish(token->generation, std::move(warm)));
        playCurrent(app);
        CHECK(app.coverBitmap && !app.coverStale);
        auto original = app.coverBitmap;
        for (int i = 0; i < 500 && app.player.state() == WasapiPlayer::State::Starting; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        CHECK(app.player.state() == WasapiPlayer::State::Playing);
        CHECK(refreshMetadata(app));
        ensureCoverBitmap(app);
        CHECK(!app.coverStale && app.coverBitmap.Get() == original.Get());
        CHECK(app.coverTarget && !app.coverLoads->matches(*app.coverTarget));
        app.lastState = app.player.state();
        const auto revision = app.player.metadataRevision();
        // A late UI tick must not rewind the samples already played in
        // the next contiguous chapter, even with next-file prefetch off.
        CHECK(app.player.seek(2250));
        for (int i = 0; i < 500 && app.player.seekPending(); ++i) Sleep(5);
        CHECK(!app.player.seekPending() && app.player.positionMs() >= 2250);
        app.settingsDirty = app.playlistDirty = false;
        wndProc(app.hwnd, WM_TIMER, kUiTimer, 0);
        CHECK(app.order.current() == 1 && app.selectedQueueIndex == 1);
        CHECK(!app.player.seekPending() && app.player.positionMs() >= 2250);
        CHECK(app.player.metadataRevision() == revision && trackArtist(app) == L"Guest");
        playQueueIndex(app, 0);
        playQueueIndex(app, 1);
        CHECK(app.player.metadataRevision() == revision && app.cueDisplayDirty);
        CHECK(trackArtist(app) == L"Guest");
        wchar_t title[64]{};
        GetWindowTextW(app.hwnd, title, 64);
        CHECK(std::wstring(title) == L"Song - Crystune");
        app.settingsDirty = false; // Never touch the user's registry in this test.
        app.playlistDirty = false;
        wndProc(app.hwnd, WM_TIMER, kUiTimer, 0);
        CHECK(!app.cueDisplayDirty && app.player.metadataRevision() == revision);
        CHECK(!app.coverStale && app.coverBitmap.Get() == original.Get());
        CHECK(app.coverTarget && sameCover(app, wav.wstring(), coverDecodeMaxPx(app)));
        stopPlayback(app);
        app.device.releaseAll();
        DestroyWindow(app.hwnd);
        app.hwnd = nullptr;
    }
    std::filesystem::remove(wav);
    CoUninitialize();
    std::cout << "same-file CUE, title refresh, and preloaded artwork reuse passed\n";
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc > 1 && std::string_view(argv[1]) == "--playback") return testCuePlayback();
    testSharedArtwork();
    const auto root = std::filesystem::temp_directory_path() /
        (L"crystune-cue-test-" + std::to_wstring(GetTickCount64()));
    std::filesystem::create_directories(root);
    const auto audio = root / L"album.wav";
    {
        std::ofstream dummy(audio, std::ios::binary);
        dummy << "RIFF";
    }
    const auto cue = root / L"album.cue";
    {
        std::ofstream output(cue, std::ios::binary);
        output
            << "PERFORMER \"Album Artist\"\n"
            << "TITLE \"Album Title\"\n"
            << "FILE \"album.wav\" WAVE\n"
            << "  TRACK 01 AUDIO\n"
            << "    TITLE \"Intro\"\n"
            << "    INDEX 01 00:00:00\n"
            << "  TRACK 02 AUDIO\n"
            << "    TITLE \"Second & Song\"\n"
            << "    PERFORMER \"Guest\"\n"
            << "    INDEX 01 00:01:37\n"
            << "  TRACK 03 AUDIO\n"
            << "    INDEX 01 00:03:00\n";
    }

    auto playlistItems = readCueFile(cue, UiLanguage::English, true);
    CHECK(playlistItems.size() == 3);
    CHECK(playlistItems[0].cue && playlistItems[1].cue && playlistItems[2].cue);
    CHECK(playlistItems[0].path == audio.lexically_normal().wstring());
    CHECK(playlistItems[0].title == L"Intro");
    CHECK(playlistItems[0].artist == L"Album Artist");
    CHECK(playlistItems[0].startMs == 0);
    CHECK(playlistItems[0].endMs == 1493);
    CHECK(playlistItems[1].title == L"Second & Song");
    CHECK(playlistItems[1].artist == L"Guest");
    CHECK(playlistItems[1].startMs == 1493);
    CHECK(playlistItems[1].endMs == 3000);
    CHECK(playlistItems[2].title == L"Track 3");
    CHECK(playlistItems[2].startMs == 3000);
    CHECK(playlistItems[2].endMs == 0);

    const auto bomCue = root / L"bom.cue";
    {
        std::ofstream output(bomCue, std::ios::binary);
        output << "\xEF\xBB\xBF"
               << "PERFORMER \"BOM Artist\"\n"
               << "TITLE \"BOM Album\"\n"
               << "FILE \"album.wav\" WAVE\n"
               << "  TRACK 01 AUDIO\n"
               << "    TITLE \"BOM Track\"\n"
               << "    INDEX 01 00:00:00\n";
    }
    auto bomPlaylist = readCueFile(bomCue, UiLanguage::English, true);
    CHECK(bomPlaylist.size() == 1);
    CHECK(bomPlaylist[0].artist == L"BOM Artist");
    CHECK(bomPlaylist[0].title == L"BOM Track");
    auto bomAlbum = readCueFile(bomCue, UiLanguage::English, false);
    CHECK(bomAlbum.size() == 1);
    CHECK(bomAlbum[0].artist == L"BOM Artist");
    CHECK(bomAlbum[0].title == L"BOM Album");

    auto albumItems = readCueFile(cue, UiLanguage::English, false);
    CHECK(albumItems.size() == 1);
    CHECK(!albumItems[0].cue);
    CHECK(albumItems[0].path == audio.lexically_normal().wstring());
    CHECK(albumItems[0].title == L"Album Title");
    CHECK(albumItems[0].artist == L"Album Artist");
    CHECK(albumItems[0].externalChapters.size() == 3);
    CHECK(albumItems[0].externalChapters[0].title == L"Intro");
    CHECK(albumItems[0].externalChapters[0].startMs == 0);
    CHECK(albumItems[0].externalChapters[0].endMs == 1493);
    CHECK(albumItems[0].externalChapters[1].title == L"Second & Song");
    CHECK(albumItems[0].externalChapters[2].startMs == 3000);

    const auto playlist = root / L"roundtrip.m3u8";
    CHECK(writePlaylistFile(playlist, albumItems));
    auto restored = readPlaylistFile(playlist);
    CHECK(restored.size() == 1);
    CHECK(restored[0].path == albumItems[0].path);
    CHECK(restored[0].title == albumItems[0].title);
    CHECK(restored[0].externalChapters.size() == 3);
    CHECK(restored[0].externalChapters[1].title == L"Second & Song");
    CHECK(!restored[0].cue);

    CHECK(writePlaylistFile(playlist, playlistItems));
    restored = readPlaylistFile(playlist);
    CHECK(restored.size() == playlistItems.size());
    for (size_t i = 0; i < playlistItems.size(); ++i) {
        CHECK(restored[i].path == playlistItems[i].path);
        CHECK(restored[i].title == playlistItems[i].title);
        CHECK(restored[i].artist == playlistItems[i].artist);
        CHECK(restored[i].startMs == playlistItems[i].startMs);
        CHECK(restored[i].endMs == playlistItems[i].endMs);
        CHECK(restored[i].cue == playlistItems[i].cue);
    }

    App app;
    app.language = UiLanguage::English;
    app.cueAsPlaylist = false;
    auto nestedOff = expandInputFiles(app, {cue.wstring()});
    CHECK(nestedOff.size() == 1);
    CHECK(nestedOff[0].externalChapters.size() == 3);

    app.cueAsPlaylist = true;
    auto nestedOn = expandInputFiles(app, {cue.wstring()});
    CHECK(nestedOn.size() == 3);
    CHECK(nestedOn[0].cue);

    const auto multiDisc = root / L"multi-disc.cue";
    {
        std::ofstream output(multiDisc, std::ios::binary);
        output << R"(FILE "Disc 1\album.wav" WAVE
  TRACK 01 AUDIO
    TITLE "First"
    INDEX 01 00:01:00
FILE "https://example.com/ignored.wav" WAVE
  TRACK 02 AUDIO
    TITLE "Ignored"
    INDEX 01 00:02:00
FILE "Disc 2\album.wav" WAVE
  TRACK 03 AUDIO
    TITLE "Last"
    INDEX 01 00:03:00
FILE "" WAVE
  TRACK 04 AUDIO
    TITLE "Invalid"
)";
    }
    const auto discs = readCueFile(multiDisc, UiLanguage::English, true);
    CHECK(!discs.empty());
    CHECK(discs.front().path == (root / L"Disc 1" / L"album.wav").wstring());
    CHECK(discs.size() == 2);
    CHECK(discs[0].title == L"First" && discs[0].startMs == 1000);
    CHECK(discs[1].title == L"Last" && discs[1].startMs == 3000);
    CHECK(discs[1].path == (root / L"Disc 2" / L"album.wav").wstring());
    const auto unc = quotedCueValue(LR"(FILE "\\server\music\album.wav" WAVE)");
    const std::wstring uncPath = LR"(\\server\music\album.wav)";
    CHECK(unc == uncPath);

    std::filesystem::remove_all(root);
    std::cout << "CUE parser and playlist metadata roundtrip passed\n";
    return 0;
}
