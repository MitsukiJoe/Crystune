#include "WasapiPlayer.h"
#include "AudioTestSupport.h"
#include "TestChecks.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>
#include <vector>
#include <windows.h>

namespace {
std::atomic<bool> blockLookup{false};
std::atomic<bool> lookupEntered{false};
std::atomic<bool> lookupDone{false};
std::vector<float> submitted;
std::atomic<bool> capture{false};
std::atomic<bool> nextBuffered{false};
}

void testRenderedFrames(const float* samples, uint32_t frames, uint16_t channels) {
    if (capture) submitted.insert(submitted.end(), samples, samples + frames * channels);
    if (frames && samples[frames * channels - 1] >= 1024.0f / 32768) nextBuffered = true;
}

bool testShellLookup(WasapiPlayer::Metadata& metadata) {
    // Delay exactly one request. The replacement track uses the real handler.
    if (!blockLookup || lookupEntered.exchange(true)) return false;
    while (blockLookup) Sleep(1);
    metadata.title = "Old title";
    lookupDone = true;
    return true;
}

namespace {

std::string utf8(const std::filesystem::path& path) {
    const std::wstring wide = path.wstring();
    const int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide.c_str(), -1,
                                         nullptr, 0, nullptr, nullptr);
    if (size <= 1) return {};
    std::string result(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide.c_str(), -1,
                        result.data(), size, nullptr, nullptr);
    result.pop_back();
    return result;
}

void testPreloadBudget() {
    for (const uint32_t rate : {44'100u, 192'000u}) {
        const auto path = audio_test::makeSilentWav(12, rate);
        WasapiPlayer::WarmOpen warm;
        CHECK(WasapiPlayer::prepareWarmOpen(utf8(path), 0, 10000, warm));
        CHECK(warm.headFrames >= rate / 2 && warm.headFrames <= rate * 2);
        CHECK(warm.headPcm.size() == warm.headFrames * 2);
        CHECK(warm.headPcm.capacity() * sizeof(float) <= 2 * 1024 * 1024);
        warm.reset();
        CHECK(warm.headPcm.capacity() == 0);
        CHECK(WasapiPlayer::prepareWarmOpen(utf8(path), 200, 1, warm));
        CHECK(warm.headFrames == (rate + 999) / 1000);
        std::atomic<uint64_t> cancel{2};
        CHECK(!WasapiPlayer::prepareWarmOpen(utf8(path), 0, 10000, warm, &cancel, 1));
        CHECK(!warm.usable() && warm.headPcm.capacity() == 0);
        std::filesystem::remove(path);
    }
}

template <class Condition>
void waitUntil(Condition condition) {
    const auto end = GetTickCount64() + 3000;
    while (!condition() && GetTickCount64() < end) Sleep(2);
    CHECK(condition());
}

void testSlowMetadata() {
    const auto wav = audio_test::makeSilentWav(6);
    WasapiPlayer p;
    blockLookup = true;
    CHECK(p.start(utf8(wav)));
    waitUntil([] { return lookupEntered.load(); });
    waitUntil([&] { return p.state() == WasapiPlayer::State::Playing && p.positionMs() > 100; });
    const auto revision = p.metadataRevision();
    WasapiPlayer::WarmOpen warm;
    blockLookup = false;
    waitUntil([] { return lookupDone.load(); });
    waitUntil([&] { return p.metadataRevision() != revision && p.metadata().title == "Old title"; });
    CHECK(WasapiPlayer::prepareWarmOpen(utf8(wav), 0, 250, warm));
    warm.metadata.title = "New title";
    lookupEntered = lookupDone = false;
    blockLookup = true;
    CHECK(p.start(utf8(wav)));
    waitUntil([] { return lookupEntered.load(); });
    CHECK(p.start(utf8(wav), &warm));
    waitUntil([&] { return p.state() == WasapiPlayer::State::Playing &&
                           p.metadata().title == "New title"; });
    blockLookup = false;
    waitUntil([] { return lookupDone.load(); });
    waitUntil([&] { return p.positionMs() > 100; });
    CHECK(p.metadata().title == "New title");
    p.stop();
    std::filesystem::remove(wav);
}

void testContiguousPlayback() {
    // Split a packet at a non-integral millisecond and check both channels.
    constexpr size_t split = (44100 + 137) * 2;
    constexpr size_t tail = split + 44100 * 2;
    const auto a = audio_test::makeSilentWav(1, 44100, 512, 137);
    const auto b = audio_test::makeSilentWav(1, 44100, 1024);
    const auto c = audio_test::makeSilentWav(1, 48000);
    const auto tiny = audio_test::makeSilentWav(0, 44100, 1536, 733);
    WasapiPlayer::WarmOpen next, different;
    CHECK(WasapiPlayer::prepareWarmOpen(utf8(b), 0, 250, next));
    CHECK(WasapiPlayer::prepareWarmOpen(utf8(c), 0, 250, different));
    WasapiPlayer p;
    p.setVolume(0); // Inspect PCM immediately before the gain stage, never play markers.
    submitted.reserve(200000);
    capture = true;
    blockLookup = true;
    CHECK(p.start(utf8(a)));
    waitUntil([&] { return lookupEntered.load() && p.state() == WasapiPlayer::State::Playing; });
    CHECK(!p.queueNext(1, utf8(c), different) && different.usable());
    different.reset();
    next.metadata.title = "Second";
    CHECK(p.queueNext(2, utf8(b), next) && !next.usable());
    CHECK(p.withdrawNext(next) == 0 && next.usable());
    CHECK(p.queueNext(3, utf8(b), next));
    // No UI messages or polling are needed to start the second track.
    waitUntil([&] { return p.transitionId() == 3; });
    blockLookup = false;
    waitUntil([] { return lookupDone.load(); });
    waitUntil([&] { return p.positionMs() > 50; });
    CHECK(p.metadata().title == "Second");
    CHECK(p.positionMs() < 500);
    // A third track shorter than the endpoint buffer must drain once.
    CHECK(WasapiPlayer::prepareWarmOpen(utf8(tiny), 0, 10000, next));
    CHECK(next.headFrames == 733 && next.headPcm.capacity() <= 2 * 800);
    CHECK(p.queueNext(4, utf8(tiny), next));
    waitUntil([&] { return p.state() == WasapiPlayer::State::Ended; });
    CHECK(p.transitionId() == 4 && p.durationMs() == 16);
    capture = false;
    CHECK(submitted.size() == tail + 733 * 2);
    for (size_t i = 0; i < submitted.size(); ++i) {
        const int marker = i < split ? 512 : i < tail ? 1024 : 1536;
        const size_t offset = i < split ? i : i < tail ? i - split : i - tail;
        CHECK(submitted[i] == (marker + static_cast<int>(offset % 251)) / 32768.0f);
    }
    std::filesystem::remove(a);
    std::filesystem::remove(b);
    std::filesystem::remove(c);
    std::filesystem::remove(tiny);
}

void testPendingTransitionControls() {
    const auto a = audio_test::makeSilentWav(2, 44100, 512);
    const auto b = audio_test::makeSilentWav(1, 44100, 1024);
    WasapiPlayer::WarmOpen next;
    WasapiPlayer p;
    p.setVolume(0);
    CHECK(WasapiPlayer::prepareWarmOpen(utf8(b), 0, 500, next));
    CHECK(p.start(utf8(a)));
    waitUntil([&] { return p.state() == WasapiPlayer::State::Playing; });
    CHECK(p.queueNext(1, utf8(b), next));
    CHECK(p.seek(1700));
    waitUntil([&] { return nextBuffered.load(); });
    p.setPaused(true);
    CHECK(p.seek(1500));
    waitUntil([&] {return !p.seekPending();});
    CHECK(!p.transitionId() && p.wantPaused());
    CHECK(p.positionMs() >= 1499 && p.positionMs() <= 1501);
    nextBuffered = false;
    p.setPaused(false);
    waitUntil([&] { return nextBuffered.load(); });
    // The previous song still owns the device playhead. Changing the
    // queue may recover the *whole* successor, with no committed samples.
    CHECK(!p.withdrawNext(next) && next.usable() && next.headFrames == 22050);
    CHECK(next.headPcm[0] == 1024.0f / 32768);
    waitUntil([&] {return p.state() == WasapiPlayer::State::Ended;});
    CHECK(!p.transitionId() && p.durationMs() == 2000 && p.positionMs() == 2000);
    next.reset();
    std::filesystem::remove(a);
    std::filesystem::remove(b);
}
}

int main(int argc, char** argv) {
    if (argc == 2 && std::string(argv[1]) == "--preload") {
        testPreloadBudget();
        return 0;
    }
    if (audio_test::noOutputDevice()) return 77;
    if (argc == 2 && std::string(argv[1]) == "--pending") {
        testPendingTransitionControls();
        return 0;
    }
    if (argc == 2 && std::string(argv[1]) == "--continuous") {
        testContiguousPlayback();
        return 0;
    }
    if (argc == 2 && std::string(argv[1]) == "--metadata") {
        testSlowMetadata();
        return 0;
    }
    std::filesystem::path wav;
    try { wav = audio_test::makeSilentWav(); }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 2; }

    WasapiPlayer player;
    if (!player.start(utf8(wav))) {
        std::filesystem::remove(wav);
        return 3;
    }

    bool played = false;
    bool paused = false;
    bool resumed = false;
    bool seekIssued = false;
    bool ended = false;
    for (int i = 0; i < 500; ++i) {
        const auto state = player.state();
        played = played || state == WasapiPlayer::State::Playing;
        if (played && !paused) {
            if (player.durationMs() != 1000) {
                std::cerr << "unexpected duration\n";
                break;
            }
            player.setVolume(0.25f);
            player.setPaused(true);
            paused = true;
        } else if (paused && !resumed && state == WasapiPlayer::State::Paused) {
            if (!seekIssued) {
                for (int step = 0; step < 500; ++step) player.seek((step * 17) % 950);
                player.seek(600);
                seekIssued = true;
            } else if (!player.seekPending()) {
                const auto ms = player.positionMs();
                if (ms < 575 || ms > 625) {
                    std::cerr << "last seek did not land at 600ms: " << ms << '\n';
                    break;
                }
                player.setPaused(false);
                resumed = true;
            }
        }
        if (state == WasapiPlayer::State::Ended) {
            ended = true;
            // The worker has drained its last buffer. A late UI command must
            // not remain pending on a session that can no longer process it.
            if (player.seek(250) || player.seekPending()) {
                std::cerr << "ended player accepted a seek without a worker\n";
                ended = false;
            }
            break;
        }
        if (state == WasapiPlayer::State::Error) {
            std::cerr << "WASAPI error: 0x" << std::hex
                      << static_cast<uint32_t>(player.lastError()) << '\n';
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    player.stop();
    std::filesystem::remove(wav);
    if (!played) { std::cerr << "playback never entered Playing state\n"; return 4; }
    if (!ended) { std::cerr << "playback did not drain to EOF\n"; return 5; }
    if (!paused || !resumed) { std::cerr << "playback controls were not exercised\n"; return 6; }
    std::cout << "WASAPI playback, pause, seek, volume, and EOF passed\n";
    return 0;
}
